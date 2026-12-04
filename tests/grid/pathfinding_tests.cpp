#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <string>
#include <vector>

#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "grid/pathfinding.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	using namespace engine::grid;
	using namespace engine::tilemap;

	// A map drawn in text: '.' floor, '#' wall, '~' water, 'v' a ledge hopped down.
	struct Map
	{
		Registry registry;

		explicit Map(const std::vector<std::string>& rows)
		{
			const Entity tileset = registry.Create();
			registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, 80, 20},
			                                       .tileWidth = 20,
			                                       .tileHeight = 20,
			                                       .flags = {0, kSolid, kWater, kOneWayDown}});
			const Entity layer = registry.Create();
			registry.Add<engine::graphics::Transform>(layer, engine::graphics::Position{0.0f, 0.0f});
			TileLayer tiles{.tileset = tileset, .tiles = {}};
			ResizeLayer(tiles, static_cast<int>(rows[0].size()), static_cast<int>(rows.size()));
			for (std::size_t row = 0; row < rows.size(); ++row)
			{
				for (std::size_t column = 0; column < rows[row].size(); ++column)
				{
					const char c = rows[row][column];
					const TileId id = c == '#' ? 2 : c == '~' ? 3 : c == 'v' ? 4 : 1;
					SetTile(tiles, {static_cast<int>(column), static_cast<int>(row)}, id);
				}
			}
			registry.Add<TileLayer>(layer, std::move(tiles));
		}
	};
} // namespace

TEST_CASE("A path across open floor is the shortest one, not counting the start", "[grid][path]")
{
	Map map({".....", ".....", "....."});
	const auto path = FindPath(map.registry, {0, 0}, {4, 2});
	REQUIRE(path.size() == 6);
	CHECK(path.back() == Cell{4, 2});
	// Every step is to a neighbour.
	Cell at{0, 0};
	for (const Cell step : path)
	{
		CHECK(DirectionTo(at, step) != Direction::None);
		at = step;
	}
}

TEST_CASE("A path goes round walls and water, and fails when the goal is walled in", "[grid][path]")
{
	Map map({"..#..", "..#..", "..~..", "....."});
	const auto path = FindPath(map.registry, {0, 0}, {4, 0});
	REQUIRE_FALSE(path.empty());
	CHECK(path.size() == 4 + 3 + 3); // down 3, across 4, up 3
	for (const Cell step : path)
		CHECK((CellFlags(map.registry, step) & (kSolid | kWater)) == 0);

	Map closed({".#.", "##.", "..."});
	CHECK(FindPath(closed.registry, {0, 0}, {2, 2}).empty());
}

TEST_CASE("A path to the start, or to a wall, is empty", "[grid][path]")
{
	Map map({"..#"});
	CHECK(FindPath(map.registry, {0, 0}, {0, 0}).empty());
	CHECK(FindPath(map.registry, {0, 0}, {2, 0}).empty());
	CHECK(FindPath(map.registry, {0, 0}, {9, 9}).empty()); // off the map, which reads as solid
}

TEST_CASE("A ledge is crossed only the way it allows", "[grid][path]")
{
	Map map({"...", "###", "..."});
	map.registry.Each<TileLayer>([](Entity, TileLayer& layer)
	{
		SetTile(layer, {1, 1}, 4);
	});
	CHECK_FALSE(FindPath(map.registry, {1, 0}, {1, 2}).empty()); // hopped down
	CHECK(FindPath(map.registry, {1, 2}, {1, 0}).empty());       // not climbed back
}

TEST_CASE("The blocked flags can be changed, so a swimmer crosses water", "[grid][path]")
{
	Map map({".~~~."});
	CHECK(FindPath(map.registry, {0, 0}, {4, 0}).empty());
	PathOptions swimmer;
	swimmer.blockedBy = kSolid;
	CHECK(FindPath(map.registry, {0, 0}, {4, 0}, swimmer).size() == 4);
}

TEST_CASE("Reaching a cell next to the goal stops one short", "[grid][path]")
{
	Map map({"....#"});
	PathOptions options;
	options.reachAdjacent = true;
	const auto path = FindPath(map.registry, {0, 0}, {4, 0}, options); // the wall's neighbour
	REQUIRE(path.size() == 3);
	CHECK(path.back() == Cell{3, 0});
	CHECK(FindPath(map.registry, {3, 0}, {4, 0}, options).empty()); // already next to it
}

TEST_CASE("A path goes round a standing actor when asked to", "[grid][path]")
{
	Map map({"...", "...", "..."});
	const Entity npc = map.registry.Create();
	GridActor actor;
	actor.column = 1;
	actor.row = 1;
	map.registry.Add<GridActor>(npc, actor);

	const auto straight = FindPath(map.registry, {1, 0}, {1, 2});
	CHECK(straight.size() == 2);

	PathOptions options;
	options.avoidActors = true;
	const auto around = FindPath(map.registry, {1, 0}, {1, 2}, options);
	REQUIRE(around.size() == 4);
	for (const Cell step : around)
		CHECK_FALSE(step == Cell{1, 1});

	// The goal itself is allowed: walking up to the NPC's own cell.
	const auto onto = FindPath(map.registry, {1, 0}, {1, 1}, options);
	CHECK(onto.size() == 1);
}

TEST_CASE("The search gives up after maxVisited cells", "[grid][path]")
{
	Map map({"...................."});
	PathOptions options;
	options.maxVisited = 5;
	CHECK(FindPath(map.registry, {0, 0}, {19, 0}, options).empty());
	options.maxVisited = 100;
	CHECK(FindPath(map.registry, {0, 0}, {19, 0}, options).size() == 19);
}

TEST_CASE("DirectionTo names the way to a neighbour", "[grid][path]")
{
	CHECK(DirectionTo({2, 2}, {2, 1}) == Direction::Up);
	CHECK(DirectionTo({2, 2}, {2, 3}) == Direction::Down);
	CHECK(DirectionTo({2, 2}, {1, 2}) == Direction::Left);
	CHECK(DirectionTo({2, 2}, {3, 2}) == Direction::Right);
	CHECK(DirectionTo({2, 2}, {2, 2}) == Direction::None);
	CHECK(DirectionTo({2, 2}, {3, 3}) == Direction::None);
}

TEST_CASE("A line of cells has no gaps and includes both ends", "[grid][los]")
{
	const auto line = LineCells({0, 0}, {5, 2});
	REQUIRE(line.size() == 6);
	CHECK(line.front() == Cell{0, 0});
	CHECK(line.back() == Cell{5, 2});
	for (std::size_t i = 1; i < line.size(); ++i)
	{
		CHECK(std::abs(line[i].column - line[i - 1].column) <= 1);
		CHECK(std::abs(line[i].row - line[i - 1].row) <= 1);
	}
	CHECK(LineCells({3, 3}, {3, 3}).size() == 1);
	CHECK(LineCells({4, 0}, {0, 0}).front() == Cell{4, 0}); // either direction
}

TEST_CASE("A wall between two cells blocks the view, and the ends are not looked at", "[grid][los]")
{
	Map map({"..#..", "....."});
	CHECK_FALSE(HasLineOfSight(map.registry, {0, 0}, {4, 0}));
	CHECK(HasLineOfSight(map.registry, {0, 1}, {4, 1}));
	CHECK(HasLineOfSight(map.registry, {1, 0}, {2, 0})); // the wall is the target, nothing in between
	CHECK(HasLineOfSight(map.registry, {2, 0}, {2, 0}));
	// Water is not opaque by default, but can be made so.
	Map pond({".~."});
	CHECK(HasLineOfSight(pond.registry, {0, 0}, {2, 0}));
	CHECK_FALSE(HasLineOfSight(pond.registry, {0, 0}, {2, 0}, kSolid | kWater));
}

TEST_CASE("Facing sees a straight line up to the range and stops at a wall", "[grid][los]")
{
	Map map({".......", "...#...", "......."});
	const auto right = CellsInFacing(map.registry, {0, 1}, Direction::Right, 5);
	REQUIRE(right.size() == 2);
	CHECK(right[0] == Cell{1, 1});
	CHECK(right[1] == Cell{2, 1});

	CHECK(CellsInFacing(map.registry, {0, 0}, Direction::Right, 3).size() == 3);
	CHECK(CellsInFacing(map.registry, {0, 0}, Direction::Right, 0).empty());
	CHECK(CellsInFacing(map.registry, {0, 0}, Direction::None, 3).empty());
	CHECK(CellsInFacing(map.registry, {0, 0}, Direction::Left, 3).empty()); // the map edge is solid
	CHECK(CellsInFacing(map.registry, {0, 0}, Direction::Down, 5).size() == 2);
}

TEST_CASE("SeesInFacing answers whether a target is in the line of sight", "[grid][los]")
{
	Map map({".......", "...#...", "......."});
	CHECK(SeesInFacing(map.registry, {0, 0}, Direction::Right, 5, {4, 0}));
	CHECK_FALSE(SeesInFacing(map.registry, {0, 0}, Direction::Right, 3, {4, 0})); // too far
	CHECK_FALSE(SeesInFacing(map.registry, {0, 0}, Direction::Down, 5, {4, 0}));  // wrong way
	CHECK_FALSE(SeesInFacing(map.registry, {0, 1}, Direction::Right, 6, {5, 1})); // behind the wall
}

TEST_CASE("Reaching a neighbour of the goal takes the nearest one by the real way round", "[grid][path]")
{
	// The goal (3,1) is walled on its left; the nearest neighbour to walk to is above it, not the one the straight
	// line points at.
	Map map({".....",
	         "..#..",
	         "..#.."});
	PathOptions options;
	options.reachAdjacent = true;
	const auto path = FindPath(map.registry, {0, 1}, {3, 1}, options);
	REQUIRE_FALSE(path.empty());
	CHECK(path.size() == 4); // (0,0) (1,0) (2,0) (3,0)
	CHECK(path.back() == Cell{3, 0});
}
