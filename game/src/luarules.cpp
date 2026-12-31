#include "luarules.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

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

		[[nodiscard]] Direction ToDirection(int number)
		{
			return number >= 0 && number <= 4 ? static_cast<Direction>(number) : Direction::None;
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
			dir["None"] = 0;
			dir["Up"] = 1;
			dir["Down"] = 2;
			dir["Left"] = 3;
			dir["Right"] = 4;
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
				// A hash of the maze, so the script can keep what it worked out until the maze changes.
				const auto& map = world.resources.Get<TileMap>();
				std::uint64_t hash = 14695981039346656037ull;
				const auto mix = [&hash](std::uint64_t value)
				{
					hash = (hash ^ value) * 1099511628211ull;
				};
				mix(map.Width());
				mix(map.Height());
				for (std::size_t row = 0; row < map.Height(); ++row)
				{
					for (std::size_t column = 0; column < map.Width(); ++column)
						mix(static_cast<std::uint64_t>(map.At(TileAt(static_cast<int>(column), static_cast<int>(row)))));
				}
				return std::to_string(hash);
			});
			game.set_function("CanEnter", [&world](int column, int row, int direction, sol::optional<bool> throughDoor)
			{
				const auto& map = world.resources.Get<TileMap>();
				if (!OnMap(map, column, row)) return false;
				return CanEnter(map, TileAt(column, row), ToDirection(direction), throughDoor.value_or(false));
			});
			game.set_function("Neighbour", [&world](sol::this_state state, int column, int row, int direction)
			{
				sol::variadic_results results;
				const auto& map = world.resources.Get<TileMap>();
				if (!OnMap(map, column, row)) return results;
				const std::optional<TilePosition> next = Neighbour(map, TileAt(column, row), ToDirection(direction));
				if (!next) return results;
				results.push_back(sol::make_object(state, static_cast<int>(next->column)));
				results.push_back(sol::make_object(state, static_cast<int>(next->row)));
				return results;
			});
			game.set_function("Turn", [&world](int direction, sol::optional<int> column, sol::optional<int> row)
			{
				SteerResult& result = world.resources.Get<SteerAnswer>().result;
				result.turn = ToDirection(direction);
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

		void BindGame(World& world, ScriptManager& scripts)
		{
			sol::state& lua = scripts.State().Lua();
			sol::table game = lua.create_named_table("Game");
			const PickupPoints& pickups = world.resources.Get<PickupPoints>(); // from pickups.json
			game["PelletPoints"] = pickups.pellet;
			game["PowerPelletPoints"] = pickups.powerPellet;
			game["FruitPoints"] = pickups.fruit;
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
		game["PelletPoints"] = points.pellet;
		game["PowerPelletPoints"] = points.powerPellet;
		game["FruitPoints"] = points.fruit;
	}
} // namespace game
