#include <catch2/catch_test_macros.hpp>

#include "ecs/name.hpp"
#include "ecs/world.hpp"
#include "grid/gridactor.hpp"
#include "editor/mapobjecttool.hpp"
#include "editor/tilelayertool.hpp"
#include "graphics/transform.hpp"
#include "maps/maps.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::World;
	using namespace engine;

	void AddLayer(World& world)
	{
		const Entity tileset = world.registry.Create();
		world.registry.Add<tilemap::Tileset>(
		    tileset, tilemap::Tileset{.source = {0, 0, 32, 32}, .tileWidth = 16, .tileHeight = 16, .flags = {}});
		const Entity entity = world.registry.Create();
		world.registry.Add<graphics::Transform>(entity, graphics::Position{0, 0});
		tilemap::TileLayer layer{.tileset = tileset, .tiles = {}};
		tilemap::ResizeLayer(layer, 4, 4);
		world.registry.Add<tilemap::TileLayer>(entity, std::move(layer));
	}

	std::size_t Count(World& world)
	{
		std::size_t count = 0;
		world.registry.Each<maps::Warp>([&](Entity, const maps::Warp&) { ++count; });
		return count;
	}
} // namespace

TEST_CASE("Map objects add Warp and Spawn point to the palette after the tiles", "[editor][maps]")
{
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));
	REQUIRE(tool.palette.size() == 6);
	CHECK(tool.palette[4] == "Warp");
	CHECK(tool.palette[5] == "Spawn point");
}

TEST_CASE("Painting a warp or spawn point creates it once per cell, and erasing removes it", "[editor][maps]")
{
	World world;
	AddLayer(world);
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));

	tool.paint(world, 4, {1, 2});
	tool.paint(world, 4, {1, 2}); // already there
	tool.paint(world, 5, {3, 0});
	CHECK(Count(world) == 1);

	const auto markers = tool.markers(world);
	REQUIRE(markers.size() == 2);
	CHECK(markers[0].cell == editor::GridCell{1, 2});
	CHECK(markers[0].facing == grid::Direction::Down);
	CHECK(markers[1].cell == editor::GridCell{3, 0});
	CHECK(markers[1].label == "Spawn");

	tool.erase(world, {1, 2});
	CHECK(Count(world) == 0);
	CHECK(tool.markers(world).size() == 1);
}

TEST_CASE("Tiles still paint through the map object tool, and objects are not copied", "[editor][maps]")
{
	World world;
	AddLayer(world);
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));

	tool.paint(world, 1, {0, 0});
	REQUIRE(tool.kindAt(world, {0, 0}).has_value());
	CHECK(*tool.kindAt(world, {0, 0}) == 1);

	tool.paint(world, 4, {2, 2});
	CHECK_FALSE(tool.kindAt(world, {2, 2}).has_value()); // a warp is not a tile
}

TEST_CASE("A warp's marker names its target map", "[editor][maps]")
{
	World world;
	AddLayer(world);
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));
	tool.paint(world, 4, {0, 1});
	world.registry.Each<maps::Warp>([](Entity, maps::Warp& warp)
	{
		warp.toMap = "cave";
		warp.toFacing = grid::Direction::Left;
	});
	const auto markers = tool.markers(world);
	REQUIRE(markers.size() == 1);
	CHECK(markers[0].label == "Warp to cave");
	CHECK(markers[0].facing == grid::Direction::Left);
}

TEST_CASE("Grid actors show as markers with their name and facing", "[editor][maps]")
{
	World world;
	AddLayer(world);
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));
	const Entity npc = world.registry.Create();
	world.registry.Add<ecs::Name>(npc, engine::ecs::Name{"Guard"});
	grid::GridActor actor;
	actor.column = 2;
	actor.row = 3;
	actor.facing = grid::Direction::Right;
	world.registry.Add<grid::GridActor>(npc, actor);
	const auto markers = tool.markers(world);
	REQUIRE(markers.size() == 1);
	CHECK(markers[0].label == "Guard");
	CHECK(markers[0].cell == editor::GridCell{2, 3});
	CHECK(markers[0].facing == grid::Direction::Right);
}

TEST_CASE("Erasing a cell removes its tile, warp and spawn point together", "[editor][maps]")
{
	World world;
	AddLayer(world);
	const auto tool = editor::WithMapObjects(editor::TileLayerTool(4));
	tool.paint(world, 1, {1, 1});
	tool.paint(world, 4, {1, 1});
	tool.paint(world, 5, {1, 1});
	tool.paint(world, 5, {2, 2}); // a neighbour that stays
	REQUIRE(tool.kindAt(world, {1, 1}).has_value());
	REQUIRE(tool.markers(world).size() == 3);

	tool.erase(world, {1, 1});
	CHECK_FALSE(tool.kindAt(world, {1, 1}).has_value());
	const auto markers = tool.markers(world);
	REQUIRE(markers.size() == 1);
	CHECK(markers[0].cell == editor::GridCell{2, 2});
}

TEST_CASE("Map objects follow a palette that depends on the tileset", "[editor][maps]")
{
	engine::ecs::World world;
	const auto tool = engine::editor::WithMapObjects(engine::editor::TileLayerTool());
	CHECK(engine::editor::PaletteOf(tool, world).size() == 2); // no layer yet: just Warp and Spawn point
	CHECK(engine::editor::PaletteOf(tool, world).front() == "Warp");
}

TEST_CASE("Map objects sit after the tileset's tiles, wherever the sheet ends", "[editor][maps]")
{
	World world;
	AddLayer(world); // 32x32 sheet of 16x16 tiles: 4 tiles
	const auto tool = editor::WithMapObjects(editor::TileLayerTool());
	REQUIRE(editor::PaletteOf(tool, world).size() == 6);

	tool.paint(world, 3, {1, 1}); // the last tile
	CHECK(Count(world) == 0);
	tool.paint(world, 4, {2, 2}); // Warp
	CHECK(Count(world) == 1);

	// A bigger sheet moves the Warp entry with it.
	world.registry.Each<tilemap::Tileset>([](Entity, tilemap::Tileset& tileset) { tileset.source = {0, 0, 48, 32}; });
	REQUIRE(editor::PaletteOf(tool, world).size() == 8); // 6 tiles
	tool.paint(world, 4, {0, 0});                        // now a tile
	CHECK(Count(world) == 1);
	tool.paint(world, 6, {3, 3}); // Warp
	CHECK(Count(world) == 2);
}
