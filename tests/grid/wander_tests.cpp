#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/random.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "grid/wander.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	using namespace engine::grid;
	using namespace engine::tilemap;

	constexpr std::uint32_t kGrass = kFirstGameFlag;

	// A map drawn in text: '.' floor, '#' wall, 'g' grass (flag kGrass), 'f' a flowerbed (flag kGrass << 1).
	struct Map
	{
		Registry registry;

		explicit Map(const std::vector<std::string>& rows)
		{
			const Entity tileset = registry.Create();
			registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, 100, 20},
			                                       .tileWidth = 20,
			                                       .tileHeight = 20,
			                                       .flags = {0, kSolid, kGrass, kGrass << 1}});
			const Entity layer = registry.Create();
			registry.Add<engine::graphics::Transform>(layer, engine::graphics::Position{0.0f, 0.0f});
			TileLayer tiles{.tileset = tileset, .tiles = {}};
			ResizeLayer(tiles, static_cast<int>(rows[0].size()), static_cast<int>(rows.size()));
			for (std::size_t row = 0; row < rows.size(); ++row)
			{
				for (std::size_t column = 0; column < rows[row].size(); ++column)
				{
					const char c = rows[row][column];
					const TileId id = c == '#' ? 2 : c == 'g' ? 3 : c == 'f' ? 4 : 1;
					SetTile(tiles, {static_cast<int>(column), static_cast<int>(row)}, id);
				}
			}
			tiles.properties = true;
			registry.Add<TileLayer>(layer, std::move(tiles));
		}

		Entity AddWalker(int column, int row, Wander wander)
		{
			const Entity entity = registry.Create();
			registry.Add<GridActor>(entity, GridActor{.column = column, .row = row, .speed = 8.0f});
			registry.Add<Wander>(entity, wander);
			return entity;
		}

		// Runs `steps` updates of a tenth of a second.
		void Run(engine::core::Random& random, int steps, const WanderRule& rule = {})
		{
			for (int i = 0; i < steps; ++i)
			{
				UpdateWanderers(registry, 0.1f, random, rule);
				UpdateGridActors(registry, 0.1f);
			}
		}
	};
} // namespace

TEST_CASE("A wanderer walks, and stays within its radius of home", "[grid][wander]")
{
	Map map({".........", ".........", ".........", ".........", ".........", ".........", "........."});
	const Entity npc = map.AddWalker(4, 3, Wander{.radius = 2, .minPause = 0.1f, .maxPause = 0.3f});
	engine::core::Random random(7);
	int moves = 0;
	int lastColumn = 4;
	int lastRow = 3;
	for (int i = 0; i < 400; ++i)
	{
		map.Run(random, 1);
		const auto& actor = map.registry.GetComponent<GridActor>(npc);
		CHECK(std::abs(actor.column - 4) <= 2);
		CHECK(std::abs(actor.row - 3) <= 2);
		if (actor.column != lastColumn || actor.row != lastRow) ++moves;
		lastColumn = actor.column;
		lastRow = actor.row;
	}
	CHECK(moves > 20);
	const auto& wander = map.registry.GetComponent<Wander>(npc);
	CHECK(wander.homeSet);
	CHECK(wander.homeColumn == 4);
	CHECK(wander.homeRow == 3);
}

TEST_CASE("A wanderer does not stray into walls or other characters", "[grid][wander]")
{
	Map map({"#####", "#...#", "#####"});
	const Entity a = map.AddWalker(1, 1, Wander{.radius = -1, .minPause = 0.1f, .maxPause = 0.2f});
	const Entity b = map.AddWalker(3, 1, Wander{.radius = -1, .minPause = 0.1f, .maxPause = 0.2f});
	engine::core::Random random(3);
	for (int i = 0; i < 300; ++i)
	{
		map.Run(random, 1);
		const auto& first = map.registry.GetComponent<GridActor>(a);
		const auto& second = map.registry.GetComponent<GridActor>(b);
		CHECK(first.row == 1);
		CHECK(second.row == 1);
		CHECK((first.column != second.column || first.row != second.row));
	}
}

TEST_CASE("onlyOn keeps a wanderer in the grass and avoid keeps it off the flowerbeds", "[grid][wander]")
{
	Map grass({"......", ".gggg.", ".gggg.", "......"});
	const Entity creature = grass.AddWalker(2, 1, Wander{.radius = -1, .minPause = 0.1f, .maxPause = 0.2f, .onlyOn = kGrass});
	engine::core::Random random(11);
	for (int i = 0; i < 300; ++i)
	{
		grass.Run(random, 1);
		const auto& actor = grass.registry.GetComponent<GridActor>(creature);
		CHECK((CellFlags(grass.registry, {actor.column, actor.row}) & kGrass) != 0);
	}

	Map beds({"...f.", "...f.", "...f."});
	const Entity villager = beds.AddWalker(0, 1, Wander{.radius = -1, .minPause = 0.1f, .maxPause = 0.2f, .avoid = kGrass << 1});
	for (int i = 0; i < 300; ++i)
	{
		beds.Run(random, 1);
		CHECK(beds.registry.GetComponent<GridActor>(villager).column < 3);
	}
}

TEST_CASE("A rule callback and paused both hold a wanderer back", "[grid][wander]")
{
	Map map({".....", ".....", "....."});
	const Entity npc = map.AddWalker(2, 1, Wander{.radius = -1, .minPause = 0.1f, .maxPause = 0.2f});
	engine::core::Random random(5);
	// Never allowed anywhere: it never moves.
	map.Run(random, 100, [](Entity, Cell) { return false; });
	CHECK(map.registry.GetComponent<GridActor>(npc).column == 2);
	CHECK(map.registry.GetComponent<GridActor>(npc).row == 1);

	map.registry.GetComponent<Wander>(npc).paused = true;
	map.Run(random, 100);
	CHECK(map.registry.GetComponent<GridActor>(npc).column == 2);
	CHECK(map.registry.GetComponent<GridActor>(npc).row == 1);

	map.registry.GetComponent<Wander>(npc).paused = false;
	map.Run(random, 200);
	const auto& actor = map.registry.GetComponent<GridActor>(npc);
	CHECK((actor.column != 2 || actor.row != 1));
}

TEST_CASE("The same seed gives the same walk", "[grid][wander]")
{
	const auto walk = [](std::uint64_t seed)
	{
		Map map({".......", ".......", ".......", "......."});
		const Entity npc = map.AddWalker(3, 1, Wander{.radius = 3, .minPause = 0.1f, .maxPause = 0.4f});
		engine::core::Random random(seed);
		std::vector<int> cells;
		for (int i = 0; i < 100; ++i)
		{
			map.Run(random, 1);
			const auto& actor = map.registry.GetComponent<GridActor>(npc);
			cells.push_back(actor.column * 10 + actor.row);
		}
		return cells;
	};
	CHECK(walk(42) == walk(42));
	CHECK(walk(42) != walk(43));
}

TEST_CASE("WanderSystem makes its own random numbers, and an explicit home is kept", "[grid][wander]")
{
	engine::ecs::World world;
	const Entity tileset = world.registry.Create();
	world.registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, 20, 20}, .tileWidth = 20, .tileHeight = 20, .flags = {0}});
	const Entity layer = world.registry.Create();
	world.registry.Add<engine::graphics::Transform>(layer, engine::graphics::Position{0.0f, 0.0f});
	TileLayer tiles{.tileset = tileset, .tiles = {}};
	ResizeLayer(tiles, 9, 3);
	for (int column = 0; column < 9; ++column)
		for (int row = 0; row < 3; ++row)
			SetTile(tiles, {column, row}, 1);
	world.registry.Add<TileLayer>(layer, std::move(tiles));

	const Entity npc = world.registry.Create();
	world.registry.Add<GridActor>(npc, GridActor{.column = 0, .row = 1, .speed = 8.0f});
	world.registry.Add<Wander>(npc, Wander{.homeColumn = 0,
	                                       .homeRow = 1,
	                                       .homeSet = true,
	                                       .radius = 1,
	                                       .minPause = 0.5f,
	                                       .maxPause = 0.1f}); // min above max: the pause is just minPause
	engine::ecs::FrameContext context;
	context.dt = 0.1;
	for (int i = 0; i < 200; ++i)
	{
		WanderSystem(world, context);
		GridActorSystem(world, context);
		CHECK(world.registry.GetComponent<GridActor>(npc).column <= 1);
	}
	CHECK(world.resources.Has<WanderRandom>());
	CHECK(world.registry.GetComponent<Wander>(npc).homeColumn == 0);
}
