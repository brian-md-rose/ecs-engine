#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include "core/log.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "enemymodes.hpp"
#include "enemytuning.hpp"
#include "grid/direction.hpp"
#include "luarules.hpp"
#include "pickups.hpp"
#include "scripting/scriptmanager.hpp"
#include "tilemap.hpp"

// The enemies' AI is assets/scripts/ai.lua. These tests ask it, through SteerEnemy, the way the steering system does.
namespace
{
	using engine::grid::Direction;
	using game::Goal;
	using game::Personality;
	using game::SteerQuery;
	using game::SteerResult;
	using game::TileMap;
	using game::TilePosition;

	[[nodiscard]] TilePosition At(std::size_t column, std::size_t row)
	{
		return {.column = column, .row = row};
	}

	// A world with a maze and the game's real rules and AI scripts loaded.
	struct Fixture
	{
		engine::ecs::World world;
		engine::ecs::Scheduler scheduler;

		TilePosition spawn = At(3, 3); // where an enemy of the test maze starts: its home when it has no house

		explicit Fixture(std::string_view maze)
		{
			game::TileMapResult result = game::ParseTileMap(maze);
			REQUIRE(result.map.has_value());
			world.resources.Emplace<TileMap>(*result.map);
			world.resources.Emplace<game::PickupPoints>();
			const std::filesystem::path scripts = std::filesystem::path{GAME_ASSETS_DIR} / "scripts";
			game::AddLuaRules(world, scheduler, scripts / "rules.lua", scripts / "ai.lua");
		}

		// An enemy of `kind` on `tile` going `heading`, with `goal`. Chasing needs the player, who is at `player`.
		[[nodiscard]] SteerResult Steer(Goal goal, Personality kind, TilePosition tile, Direction heading,
		                                std::optional<TilePosition> player = std::nullopt,
		                                Direction playerHeading = Direction::None, bool throughDoor = false,
		                                std::optional<TilePosition> ally = std::nullopt, std::uint32_t roll = 0)
		{
			SteerQuery query;
			query.goal = goal;
			query.kind = kind;
			query.spawn = spawn;
			query.mover.tile = tile;
			query.mover.direction = heading;
			query.mover.throughDoor = throughDoor;
			query.roll = roll;
			if (player)
			{
				query.player = game::GridMover{.tile = *player, .direction = playerHeading};
				query.ally = ally;
			}
			return game::SteerEnemy(world, query);
		}

		// Chases the tile as Grit does: straight for the player's tile.
		[[nodiscard]] Direction Toward(TilePosition tile, Direction heading, TilePosition target,
		                               bool throughDoor = false)
		{
			return Steer(Goal::Chase, Personality::Grit, tile, heading, target, Direction::None, throughDoor).turn;
		}
	};

	// A junction at column 3 of row 3, with the door below it; a tunnel through row 3; a dead end at column 1 of row 5.
	constexpr std::string_view kSteerMaze = "#######\n"   // 0
	                                        "#..P..#\n"   // 1
	                                        "#.#.#.#\n"   // 2
	                                        "T.....T\n"   // 3
	                                        "###-###\n"   // 4
	                                        "#..E..#\n"   // 5
	                                        "#######\n";  // 6

	// Junctions at columns 1, 5 and 9 of row 3 and at column 5 of rows 1 and 5.
	constexpr std::string_view kTargetMaze = "###########\n"   // 0
	                                         "#.........#\n"   // 1
	                                         "#.###.###.#\n"   // 2
	                                         "#.........#\n"   // 3
	                                         "#.###P###.#\n"   // 4
	                                         "#....E....#\n"   // 5
	                                         "###########\n";  // 6

	constexpr TilePosition kJunction{.column = 3, .row = 3};
} // namespace

TEST_CASE("At a junction an enemy takes the exit closest to its target", "[game][ai]")
{
	Fixture f{kSteerMaze};
	// Heading right from column 2: it may go on right or turn up (the door is shut).
	CHECK(f.Toward(kJunction, Direction::Right, At(3, 0)) == Direction::Up);
	CHECK(f.Toward(kJunction, Direction::Right, At(6, 3)) == Direction::Right);
}

TEST_CASE("An enemy never turns back, even when its target is behind it", "[game][ai]")
{
	Fixture f{kSteerMaze};
	// The target is straight back to the left; up is the closer of the ways it may take.
	CHECK(f.Toward(kJunction, Direction::Right, At(0, 3)) == Direction::Up);
}

TEST_CASE("In a corridor an enemy goes on, and at a dead end it turns back", "[game][ai]")
{
	Fixture f{kSteerMaze};
	CHECK(f.Toward(At(2, 3), Direction::Right, At(0, 3)) == Direction::Right);
	CHECK(f.Toward(At(1, 5), Direction::Left, At(0, 5)) == Direction::Right);
}

TEST_CASE("An enemy standing still may leave any open way", "[game][ai]")
{
	Fixture f{kSteerMaze};
	CHECK(f.Toward(kJunction, Direction::None, At(0, 3)) == Direction::Left);
}

TEST_CASE("Ties go to the exit earlier in the tie-break order: right, down, left, up", "[game][ai]")
{
	CHECK(game::kTieBreakOrder[0] == Direction::Right);
	CHECK(game::kTieBreakOrder[1] == Direction::Down);
	CHECK(game::kTieBreakOrder[2] == Direction::Left);
	CHECK(game::kTieBreakOrder[3] == Direction::Up);

	Fixture f{kSteerMaze};
	// Every pair of neighbours in the order, each pair one tile from the target.
	CHECK(f.Toward(kJunction, Direction::Up, At(3, 3)) == Direction::Right);   // right, left, up
	CHECK(f.Toward(At(3, 1), Direction::Right, At(4, 2)) == Direction::Right); // right before down
	CHECK(f.Toward(At(3, 1), Direction::Left, At(2, 2)) == Direction::Down);   // down before left
	CHECK(f.Toward(kJunction, Direction::Left, At(2, 2)) == Direction::Left);  // left before up
}

TEST_CASE("Only an enemy allowed through the door can steer through it", "[game][ai]")
{
	Fixture f{kSteerMaze};
	const TilePosition inside = At(3, 6);
	CHECK(f.Toward(kJunction, Direction::Left, inside) == Direction::Left);
	CHECK(f.Toward(kJunction, Direction::Left, inside, true) == Direction::Down);
	CHECK(f.Toward(At(3, 5), Direction::None, At(3, 0), true) == Direction::Up);
}

TEST_CASE("An enemy can steer out through a tunnel", "[game][ai]")
{
	Fixture f{kSteerMaze};
	CHECK(f.Toward(At(6, 3), Direction::Right, At(0, 0)) == Direction::Right);
	CHECK(f.Toward(At(0, 3), Direction::Left, At(6, 0)) == Direction::Left);
}

TEST_CASE("A frightened enemy's random turn is one of its open exits, never back", "[game][ai]")
{
	Fixture f{kSteerMaze};
	// Heading right at the junction, the exits are right then up.
	for (std::uint32_t roll = 0; roll < 8; ++roll)
	{
		const SteerResult result =
		    f.Steer(Goal::Wander, Personality::Grit, kJunction, Direction::Right, std::nullopt, Direction::None, false,
		            std::nullopt, roll);
		CHECK(result.turn == (roll % 2 == 0 ? Direction::Right : Direction::Up));
		CHECK_FALSE(result.target.has_value());
	}
	// A dead end.
	CHECK(f.Steer(Goal::Wander, Personality::Grit, At(1, 5), Direction::Left, std::nullopt, Direction::None, false,
	              std::nullopt, 7)
	          .turn == Direction::Right);
}

TEST_CASE("An enemy shut in on every side stays put", "[game][ai]")
{
	Fixture f{"#####\n"
	          "#P#E#\n"
	          "#####\n"};
	CHECK(f.Toward(At(3, 1), Direction::None, At(1, 1)) == Direction::None);
	CHECK(f.Steer(Goal::Wander, Personality::Grit, At(3, 1), Direction::Up, std::nullopt, Direction::None, false,
	              std::nullopt, 3)
	          .turn == Direction::None);
}

TEST_CASE("Going home follows the shortest walk, not the straight line", "[game][ai]")
{
	// Home is the spawn at (3,3), a dead end below (3,2). From (1,2) the straight line is down into a dead end.
	Fixture f{"#######\n"
	          "#.....#\n"
	          "#.#.#.#\n"
	          "#.#E#P#\n"
	          "#######\n"};
	const SteerResult home = f.Steer(Goal::Home, Personality::Grit, At(1, 2), Direction::None);
	CHECK(home.turn == Direction::Up);
	REQUIRE(home.target.has_value());
	CHECK(*home.target == At(3, 3)); // the spawn
	// Exit, with no house, also aims for the spawn, but as the crow flies.
	CHECK(f.Steer(Goal::Exit, Personality::Grit, At(1, 2), Direction::None).turn == Direction::Down);
}

TEST_CASE("Each personality patrols towards its own corner of the maze", "[game][ai]")
{
	Fixture f{kTargetMaze};
	const auto patrol = [&f](Personality kind)
	{
		return f.Steer(Goal::Patrol, kind, At(5, 3), Direction::Right);
	};
	const auto aimedAt = [](const SteerResult& result, int column, int row)
	{
		return result.targetColumn == column && result.targetRow == row;
	};
	CHECK(aimedAt(patrol(Personality::Grit), 0, 0));
	CHECK(aimedAt(patrol(Personality::Snare), 10, 0));
	CHECK(aimedAt(patrol(Personality::Clasp), 0, 6));
	CHECK(aimedAt(patrol(Personality::Wisp), 10, 6));
}

TEST_CASE("Grit goes straight for the player's tile", "[game][ai]")
{
	Fixture f{kTargetMaze};
	const SteerResult result =
	    f.Steer(Goal::Chase, Personality::Grit, At(9, 5), Direction::Right, At(2, 1), Direction::Right);
	CHECK(result.targetColumn == 2);
	CHECK(result.targetRow == 1);
}

TEST_CASE("Snare waits at the next junction on the player's way", "[game][ai]")
{
	Fixture f{kTargetMaze};
	const auto aim = [&f](TilePosition player, Direction heading)
	{
		const SteerResult result = f.Steer(Goal::Chase, Personality::Snare, At(9, 5), Direction::Right, player, heading);
		return std::pair{result.targetColumn, result.targetRow};
	};
	using Aim = std::pair<int, int>;
	CHECK(aim(At(2, 1), Direction::Right) == Aim{5, 1});
	CHECK(aim(At(1, 2), Direction::Down) == Aim{1, 3});
	CHECK(aim(At(1, 1), Direction::Left) == Aim{1, 1});  // a wall next
	CHECK(aim(At(2, 1), Direction::None) == Aim{2, 1});  // standing still
	CHECK(aim(At(6, 1), Direction::Right) == Aim{9, 1}); // stops at the wall
	CHECK(aim(At(2, 3), Direction::Right) == Aim{5, 3});
}

TEST_CASE("Snare looks no further than its lookahead down a long corridor", "[game][ai]")
{
	Fixture f{"############\n"
	          "#P........E#\n"
	          "############\n"};
	const SteerResult result =
	    f.Steer(Goal::Chase, Personality::Snare, At(10, 1), Direction::Left, At(1, 1), Direction::Right);
	CHECK(result.targetColumn == 1 + game::kSnareLookahead);
	CHECK(result.targetRow == 1);
}

TEST_CASE("Clasp closes the far side of the player from Grit", "[game][ai]")
{
	Fixture f{kTargetMaze};
	const int reach = game::kClaspReach;
	const auto aim = [&f](TilePosition ally)
	{
		const SteerResult result =
		    f.Steer(Goal::Chase, Personality::Clasp, At(1, 5), Direction::Right, At(5, 3), Direction::None, false, ally);
		return std::pair{result.targetColumn, result.targetRow};
	};
	using Aim = std::pair<int, int>;
	CHECK(aim(At(1, 3)) == Aim{5 + reach, 3}); // Grit to the left: Clasp aims right of the player
	CHECK(aim(At(8, 2)) == Aim{5 - reach, 3}); // mostly to the right: aims left
	CHECK(aim(At(4, 0)) == Aim{5, 3 + reach}); // mostly above: aims below
	CHECK(aim(At(6, 6)) == Aim{5, 3 - reach}); // mostly below: aims above, off the maze
	CHECK(aim(At(3, 1)) == Aim{5 + reach, 3}); // as far across as down: across wins
	CHECK(aim(At(5, 3)) == Aim{5, 3});         // on the player: the player's tile
}

TEST_CASE("Wisp chases from afar and backs away when close", "[game][ai]")
{
	Fixture f{kTargetMaze};
	const int comfort = game::kWispComfortDistance;
	const auto aim = [&f](TilePosition self, TilePosition player)
	{
		const SteerResult result = f.Steer(Goal::Chase, Personality::Wisp, self, Direction::Right, player);
		return std::pair{result.targetColumn, result.targetRow};
	};
	using Aim = std::pair<int, int>;
	// Further than its comfort distance: it heads for the player.
	CHECK(aim(At(1, 1), At(1 + static_cast<std::size_t>(comfort) - 2, 4)) == Aim{comfort - 1, 4});
	// Exactly at it, or closer: it aims directly away, as far again beyond itself.
	CHECK(aim(At(4, 3), At(4 + static_cast<std::size_t>(comfort), 3)) == Aim{4 - comfort, 3});
	CHECK(aim(At(5, 3), At(6, 5)) == Aim{4, 1});
}

TEST_CASE("An enemy with no player to chase heads for its spawn", "[game][ai]")
{
	Fixture f{kTargetMaze};
	f.spawn = At(1, 1);
	const SteerResult result = f.Steer(Goal::Chase, Personality::Grit, At(5, 3), Direction::Right);
	CHECK(result.targetColumn == 1);
	CHECK(result.targetRow == 1);
}

TEST_CASE("Without the AI script an enemy has no turn", "[game][ai]")
{
	engine::ecs::World world;
	SteerQuery query;
	query.goal = Goal::Chase;
	CHECK(game::SteerEnemy(world, query).turn == Direction::None);
}

TEST_CASE("Game.Dir matches the engine's Direction values", "[game][ai]")
{
	Fixture f{kTargetMaze};
	auto& lua = f.world.resources.Get<engine::scripting::ScriptManager>().State().Lua();
	CHECK(lua["Game"]["Dir"]["None"].get<int>() == static_cast<int>(Direction::None));
	CHECK(lua["Game"]["Dir"]["Up"].get<int>() == static_cast<int>(Direction::Up));
	CHECK(lua["Game"]["Dir"]["Down"].get<int>() == static_cast<int>(Direction::Down));
	CHECK(lua["Game"]["Dir"]["Left"].get<int>() == static_cast<int>(Direction::Left));
	CHECK(lua["Game"]["Dir"]["Right"].get<int>() == static_cast<int>(Direction::Right));
}

TEST_CASE("A direction outside Game.Dir is reported", "[game][ai]")
{
	Fixture f{kTargetMaze};
	auto& lua = f.world.resources.Get<engine::scripting::ScriptManager>().State().Lua();
	engine::core::SetLogHistoryCapacity(16);
	engine::core::ClearLogHistory();

	lua["Game"]["Turn"](42, 1, 1);

	bool reported = false;
	for (const engine::core::LogRecord& record : engine::core::LogHistory())
		reported = reported || (record.level == engine::core::LogLevel::Error && record.message.find("Game.Turn") != std::string::npos);
	CHECK(reported);
	engine::core::SetLogHistoryCapacity(0);
}
