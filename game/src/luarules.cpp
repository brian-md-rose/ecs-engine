#include "luarules.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>

#include "core/log.hpp"
#include "ecs/entity.hpp"
#include "enemysystems.hpp"
#include "gridmovement.hpp"
#include "tilemap.hpp"
#include "events.hpp"
#include "scoring.hpp"
#include "scripting/scriptmanager.hpp"
#include "systems.hpp"

namespace game
{
	namespace
	{
		using engine::ecs::Entity;
		using engine::ecs::World;
		using engine::scripting::ScriptManager;

		// An entity as one Lua integer: generation in the high half, id in the low half.
		std::int64_t PackEntity(Entity entity)
		{
			return static_cast<std::int64_t>((std::uint64_t{entity.generation} << 32) | entity.id);
		}

		Entity UnpackEntity(std::int64_t packed)
		{
			const auto bits = static_cast<std::uint64_t>(packed);
			return Entity{static_cast<std::uint32_t>(bits & 0xFFFFFFFFu), static_cast<std::uint32_t>(bits >> 32)};
		}

		using engine::grid::Direction;

		// Resource: the AI script's answer to the EnemySteer event being asked.
		struct SteerAnswer
		{
			SteerResult result;
		};

		// The direction numbers Lua sees are the Direction values themselves. The AI script's Opposite() relies on
		// Up/Down and Left/Right being neighbours in this order, so a change to the enum has to fail here.
		static_assert(static_cast<int>(Direction::None) == 0 && static_cast<int>(Direction::Up) + 1 == static_cast<int>(Direction::Down) &&
		                  static_cast<int>(Direction::Left) + 1 == static_cast<int>(Direction::Right) &&
		                  static_cast<int>(Direction::Up) % 2 == 1 && static_cast<int>(Direction::Left) % 2 == 1,
		              "ai.lua Opposite() needs Up/Down and Left/Right to be odd/even pairs");

		// A number from a script as a direction. Anything outside None..Right is a script mistake: it is reported
		// (with the function that got it) and treated as None.
		// Resource: which Game functions have already reported a bad direction in this world.
		struct ReportedBadDirections
		{
			std::unordered_set<std::string_view> functions;
		};

		[[nodiscard]] Direction ToDirection(World& world, int number, const char* function)
		{
			if (number >= static_cast<int>(Direction::None) && number <= static_cast<int>(Direction::Right))
				return static_cast<Direction>(number);
			// Once per function: the AI calls these many times an update, so one script mistake would flood the log.
			if (world.resources.Get<ReportedBadDirections>().functions.insert(function).second)
				engine::core::LogError(std::string("[LUA ERROR] ") + function + ": direction " + std::to_string(number) +
				                       " is not one of Game.Dir (0 to 4); reported once");
			return Direction::None;
		}

		[[nodiscard]] std::string CornerName(Corner corner)
		{
			switch (corner)
			{
			case Corner::TopLeft:
				return "TopLeft";
			case Corner::TopRight:
				return "TopRight";
			case Corner::BottomLeft:
				return "BottomLeft";
			case Corner::BottomRight:
				break;
			}
			return "BottomRight";
		}

		[[nodiscard]] TilePosition TileAt(int column, int row)
		{
			return TilePosition{.column = static_cast<std::size_t>(column), .row = static_cast<std::size_t>(row)};
		}

		[[nodiscard]] bool OnMap(const TileMap& map, int column, int row)
		{
			return column >= 0 && row >= 0 && map.Contains(TileAt(column, row));
		}

		void BindEnemyAi(World& world, sol::state& lua, sol::table& game)
		{
			sol::table dir = lua.create_table();
			dir["None"] = static_cast<int>(Direction::None);
			dir["Up"] = static_cast<int>(Direction::Up);
			dir["Down"] = static_cast<int>(Direction::Down);
			dir["Left"] = static_cast<int>(Direction::Left);
			dir["Right"] = static_cast<int>(Direction::Right);
			game["Dir"] = dir;

			sol::table tuning = lua.create_table();
			tuning["snareLookahead"] = kSnareLookahead;
			tuning["claspReach"] = kClaspReach;
			tuning["wispComfort"] = kWispComfortDistance;
			sol::table corners = lua.create_table();
			for (std::size_t i = 0; i < kPersonalityCount; ++i)
				corners[i + 1] = CornerName(kPersonalities[i].corner);
			tuning["corners"] = corners;
			game["Tuning"] = tuning;

			game.set_function("MazeSize", [&world]()
			{
				const auto& map = world.resources.Get<TileMap>();
				return std::make_tuple(static_cast<int>(map.Width()), static_cast<int>(map.Height()));
			});
			game.set_function("MazeStamp", [&world]()
			{
				// A string that differs when the maze does, so the script can keep what it worked out until then.
				return std::to_string(world.resources.Get<TileMap>().Stamp());
			});
			game.set_function("CanEnter", [&world](int column, int row, int direction, sol::optional<bool> throughDoor)
			{
				const auto& map = world.resources.Get<TileMap>();
				if (!OnMap(map, column, row)) return false;
				return CanEnter(map, TileAt(column, row), ToDirection(world, direction, "Game.CanEnter"), throughDoor.value_or(false));
			});
			game.set_function("Neighbour", [&world](sol::this_state state, int column, int row, int direction)
			{
				sol::variadic_results results;
				const auto& map = world.resources.Get<TileMap>();
				if (!OnMap(map, column, row)) return results;
				const std::optional<TilePosition> next = Neighbour(map, TileAt(column, row), ToDirection(world, direction, "Game.Neighbour"));
				if (!next) return results;
				results.push_back(sol::make_object(state, static_cast<int>(next->column)));
				results.push_back(sol::make_object(state, static_cast<int>(next->row)));
				return results;
			});
			game.set_function("Turn", [&world](int direction, sol::optional<int> column, sol::optional<int> row)
			{
				SteerResult& result = world.resources.Get<SteerAnswer>().result;
				result.turn = ToDirection(world, direction, "Game.Turn");
				result.target.reset();
				if (column && row)
				{
					result.targetColumn = *column;
					result.targetRow = *row;
					if (*column >= 0 && *row >= 0) result.target = TileAt(*column, *row);
				}
			});
		}

		[[nodiscard]] std::string GoalName(Goal goal)
		{
			switch (goal)
			{
			case Goal::Exit:
				return "exit";
			case Goal::Home:
				return "home";
			case Goal::Patrol:
				return "patrol";
			case Goal::Chase:
				return "chase";
			case Goal::Wander:
				return "wander";
			case Goal::Stay:
				break;
			}
			return "stay";
		}

		sol::table TileTable(sol::state& lua, TilePosition tile)
		{
			sol::table table = lua.create_table();
			table["col"] = static_cast<int>(tile.column);
			table["row"] = static_cast<int>(tile.row);
			return table;
		}

		// What a pellet, power pellet and fruit are worth, as the Game.* numbers the rules script reads.
		void PublishPickupPoints(sol::table& game, const PickupPoints& points)
		{
			game["PelletPoints"] = points.pellet;
			game["PowerPelletPoints"] = points.powerPellet;
			game["FruitPoints"] = points.fruit;
		}

		void BindGame(World& world, ScriptManager& scripts)
		{
			sol::state& lua = scripts.State().Lua();
			sol::table game = lua.create_named_table("Game");
			const PickupPoints& pickups = world.resources.Get<PickupPoints>(); // from pickups.json
			PublishPickupPoints(game, pickups);
			game.set_function("AddScore", [&world](int points)
			{
				world.resources.Get<Score>().points += points;
			});
			game.set_function("PelletsLeft", [&world]()
			{
				return PelletsLeft(world);
			});
			game.set_function("ClearLevel", [&world]()
			{
				ClearLevel(world);
			});
			game.set_function("LoseLife", [&world]()
			{
				LoseLife(world);
			});
			game.set_function("FrightenEnemies", [&world]()
			{
				FrightenEnemies(world);
			});
			game.set_function("NextEnemyPoints", [&world]()
			{
				return NextEnemyPoints(world);
			});
			game.set_function("SendEnemyHome", [&world](std::int64_t enemy)
			{
				SendEnemyHome(world, UnpackEntity(enemy));
			});
			BindEnemyAi(world, lua, game);
		}

		// Event handlers can't capture, so each event has its own forwarder.
		void ForwardPellet(World& world, const PelletEaten&)
		{
			world.resources.Get<ScriptManager>().Emit("PelletEaten");
		}

		void ForwardPowerPellet(World& world, const PowerPelletEaten&)
		{
			world.resources.Get<ScriptManager>().Emit("PowerPelletEaten");
		}

		void ForwardFruit(World& world, const FruitEaten&)
		{
			world.resources.Get<ScriptManager>().Emit("FruitEaten");
		}

		void ForwardEnemyEaten(World& world, const EnemyEaten& event)
		{
			world.resources.Get<ScriptManager>().Emit("EnemyEaten", PackEntity(event.enemy));
		}

		void ForwardPlayerCaught(World& world, const PlayerCaught&)
		{
			world.resources.Get<ScriptManager>().Emit("PlayerCaught");
		}
	} // namespace

	SteerResult SteerEnemy(World& world, const SteerQuery& query)
	{
		if (!world.resources.Has<SteerAnswer>() || !world.resources.Has<ScriptManager>()) return {};
		ScriptManager& scripts = world.resources.Get<ScriptManager>();
		sol::state& lua = scripts.State().Lua();

		sol::table view = lua.create_table();
		view["goal"] = GoalName(query.goal);
		view["kind"] = static_cast<int>(query.kind);
		view["col"] = static_cast<int>(query.mover.tile.column);
		view["row"] = static_cast<int>(query.mover.tile.row);
		view["dir"] = static_cast<int>(query.mover.direction);
		view["throughDoor"] = query.mover.throughDoor;
		view["roll"] = static_cast<std::int64_t>(query.roll);
		view["spawn"] = TileTable(lua, query.spawn);
		if (query.house)
		{
			view["exit"] = TileTable(lua, query.house->exit);
			view["home"] = TileTable(lua, query.house->home);
		}
		if (query.player)
		{
			sol::table player = TileTable(lua, query.player->tile);
			player["dir"] = static_cast<int>(query.player->direction);
			view["player"] = player;
			view["ally"] = TileTable(lua, query.ally.value_or(query.mover.tile));
		}

		SteerAnswer& answer = world.resources.Get<SteerAnswer>();
		answer.result = {};
		scripts.Emit("EnemySteer", view);
		return answer.result;
	}

	void AddLuaRules(World& world, engine::ecs::Scheduler& scheduler, const std::filesystem::path& rulesScript,
	                 const std::filesystem::path& aiScript)
	{
		engine::scripting::AddScripting(world, scheduler);
		ScriptManager& scripts = world.resources.Get<ScriptManager>();
		world.resources.Emplace<SteerAnswer>();
		world.resources.Emplace<ReportedBadDirections>();
		BindGame(world, scripts);

		world.events.Subscribe<PelletEaten>(ForwardPellet);
		world.events.Subscribe<PowerPelletEaten>(ForwardPowerPellet);
		world.events.Subscribe<FruitEaten>(ForwardFruit);
		world.events.Subscribe<EnemyEaten>(ForwardEnemyEaten);
		world.events.Subscribe<PlayerCaught>(ForwardPlayerCaught);

		// A missing or broken script is logged by the manager; the game then runs without rules, which shows at once.
		if (!scripts.AddGlobalScript(rulesScript.generic_string()))
			engine::core::LogError("Gameplay rules not loaded from " + rulesScript.generic_string());
		if (!aiScript.empty() && !scripts.AddGlobalScript(aiScript.generic_string()))
			engine::core::LogError("Enemy AI not loaded from " + aiScript.generic_string());
	}

	void SetPickupPoints(World& world, const PickupPoints& points)
	{
		world.resources.Get<PickupPoints>() = points;
		sol::table game = world.resources.Get<ScriptManager>().State().Lua()["Game"];
		PublishPickupPoints(game, points);
	}
} // namespace game
