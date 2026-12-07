#include <catch2/catch_test_macros.hpp>

#include "ecs/name.hpp"
#include "ecs/world.hpp"
#include "editor/tilelayertool.hpp"
#include "graphics/transform.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::World;
	using namespace engine::tilemap;

	Entity AddLayer(World& world, engine::graphics::Position at, int tileSize, int width, int height)
	{
		const Entity tileset = world.registry.Create();
		world.registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, tileSize * 2, tileSize * 2},
		                                             .tileWidth = tileSize,
		                                             .tileHeight = tileSize,
		                                             .flags = {}});
		const Entity entity = world.registry.Create();
		world.registry.Add<engine::graphics::Transform>(entity, at);
		TileLayer layer{.tileset = tileset, .tiles = {}};
		ResizeLayer(layer, width, height);
		world.registry.Add<TileLayer>(entity, std::move(layer));
		return entity;
	}
} // namespace

TEST_CASE("The tile layer tool has no grid until the scene has a layer with a tileset", "[editor][tilemap]")
{
	World world;
	const auto tool = engine::editor::TileLayerTool(4);
	CHECK_FALSE(tool.grid(world).has_value());
	AddLayer(world, {0, 0}, 20, 5, 3);
	REQUIRE(tool.grid(world).has_value());
}

TEST_CASE("The tile layer tool's grid follows the layer's position, size and tile size", "[editor][tilemap]")
{
	World world;
	AddLayer(world, {40.0f, 60.0f}, 16, 7, 5);
	const auto grid = engine::editor::TileLayerTool(4).grid(world);
	REQUIRE(grid.has_value());
	CHECK(grid->columns == 7);
	CHECK(grid->rows == 5);
	CHECK(grid->x == 40.0f);
	CHECK(grid->y == 60.0f);
	CHECK(grid->cellWidth == 16.0f);
	CHECK(grid->cellHeight == 16.0f);
}

TEST_CASE("The tile layer tool paints, reads and erases tiles", "[editor][tilemap]")
{
	World world;
	const Entity entity = AddLayer(world, {0, 0}, 20, 4, 4);
	const auto tool = engine::editor::TileLayerTool(8);
	REQUIRE(tool.palette.size() == 8);

	tool.paint(world, 2, {1, 2}); // palette index 2 is tile 3
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(entity), {1, 2}) == 3);
	CHECK(tool.kindAt(world, {1, 2}) == 2);
	CHECK_FALSE(tool.kindAt(world, {0, 0}).has_value());

	tool.paint(world, 6, {0, 0}); // the tileset only has 4 tiles
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(entity), {0, 0}) == kNoTile);

	tool.erase(world, {1, 2});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(entity), {1, 2}) == kNoTile);
	CHECK(tool.problems(world).empty());
}

TEST_CASE("The tile layer tool paints the layer it is told to, else the first", "[editor][tilemap]")
{
	World world;
	const Entity first = AddLayer(world, {0, 0}, 20, 2, 2);
	const Entity second = AddLayer(world, {0, 0}, 20, 2, 2);
	engine::editor::TileLayerTool(4).paint(world, 0, {0, 0});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(first), {0, 0}) == 1);

	const auto picked = engine::editor::TileLayerTool(4, [second](World&)
	{
		return second;
	});
	picked.paint(world, 1, {1, 1});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(second), {1, 1}) == 2);
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(first), {1, 1}) == kNoTile);
}

TEST_CASE("A negative stored tile number reads as empty in the tile layer tool", "[editor][tilemap]")
{
	World world;
	const Entity entity = AddLayer(world, {0, 0}, 20, 2, 2);
	world.registry.GetComponent<TileLayer>(entity).tiles = {-3, 1, 0, 0};
	const auto tool = engine::editor::TileLayerTool(4);
	CHECK_FALSE(tool.kindAt(world, {0, 0}).has_value());
	CHECK(tool.kindAt(world, {1, 0}) == 0);
}

TEST_CASE("The tile layer tool lists its layers and paints the one chosen", "[editor][tilemap]")
{
	World world;
	const Entity first = AddLayer(world, {0, 0}, 16, 3, 3);
	const Entity second = AddLayer(world, {0, 0}, 16, 3, 3);
	world.registry.Add<engine::ecs::Name>(second, engine::ecs::Name{"Roofs"});
	const auto tool = engine::editor::TileLayerTool(4);

	const auto names = tool.layers(world);
	REQUIRE(names.size() == 2);
	CHECK(names[1] == "Roofs");
	CHECK(tool.selectedLayer(world) == 0);

	tool.paint(world, 1, {0, 0});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(first), {0, 0}) == 2);

	tool.selectLayer(world, 1);
	CHECK(tool.selectedLayer(world) == 1);
	tool.paint(world, 2, {1, 1});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(second), {1, 1}) == 3);
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(first), {1, 1}) == kNoTile);

	tool.selectLayer(world, 9); // out of range: keeps the choice
	CHECK(tool.selectedLayer(world) == 1);
	world.registry.Destroy(second); // a chosen layer that is gone falls back to the first
	CHECK(tool.selectedLayer(world) == 0);
}

TEST_CASE("The properties overlay colours cells by what their tiles mean", "[editor][tilemap]")
{
	World world;
	const Entity entity = AddLayer(world, {0, 0}, 16, 5, 1);
	auto& layer = world.registry.GetComponent<TileLayer>(entity);
	auto& tileset = world.registry.GetComponent<Tileset>(layer.tileset);
	tileset.flags = {kSolid, kWater, kOneWayUp, kFirstGameFlag};
	tileset.source = {0, 0, 64, 16};
	SetTile(layer, {0, 0}, 1);
	SetTile(layer, {1, 0}, 2);
	SetTile(layer, {2, 0}, 4);
	SetTile(layer, {3, 0}, 3);
	SetTile(layer, {4, 0}, 0);

	const auto tool = engine::editor::TileLayerTool(4);
	REQUIRE(tool.overlays.size() == 1);
	const auto& color = tool.overlays[0].color;
	CHECK(color(world, {0, 0}) == 0xE03030A0U);
	CHECK(color(world, {1, 0}) == 0x3070E0A0U);
	CHECK(color(world, {2, 0}) == 0x30C050A0U);
	CHECK(color(world, {3, 0}) == 0xE0C030A0U); // one-way up: yellow
	CHECK(color(world, {4, 0}) == 0);           // no tile, no flags
}

TEST_CASE("The properties overlay leaves cells no property layer covers undrawn", "[editor][tilemap]")
{
	World world;
	const Entity entity = AddLayer(world, {0, 0}, 16, 2, 1);
	const auto tool = engine::editor::TileLayerTool(4);
	CHECK(tool.overlays[0].color(world, {0, 0}) == 0); // covered, no flags
	CHECK(tool.overlays[0].color(world, {5, 5}) ==
	      0); // outside every layer: CellFlags says solid, the overlay does not
	world.registry.GetComponent<TileLayer>(entity).properties = false;
	CHECK(tool.overlays[0].color(world, {0, 0}) == 0); // no layer with properties on
}

TEST_CASE("The tile layer tool's palette is as long as the layer's tileset when no count is given", "[editor][tilemap]")
{
	World world;
	const auto tool = engine::editor::TileLayerTool();
	CHECK(engine::editor::PaletteOf(tool, world).empty());
	const Entity layer = AddLayer(world, {0, 0}, 20, 5, 3); // a 2x2 sheet: 4 tiles
	CHECK(engine::editor::PaletteOf(tool, world).size() == 4);
	CHECK(engine::editor::PaletteOf(tool, world).front() == "Tile 1");

	// A bigger sheet gives a longer palette with no change to the tool, and its last tile can be painted.
	auto& tileset = world.registry.GetComponent<Tileset>(world.registry.GetComponent<TileLayer>(layer).tileset);
	tileset.source = {0, 0, 60, 40}; // 3x2 tiles
	REQUIRE(engine::editor::PaletteOf(tool, world).size() == 6);
	tool.paint(world, 5, {1, 1});
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(layer), {1, 1}) == 6);
	tool.paint(world, 6, {0, 0}); // no such tile
	CHECK(TileAt(world.registry.GetComponent<TileLayer>(layer), {0, 0}) == kNoTile);
}

TEST_CASE("A given tile count still fixes the palette", "[editor][tilemap]")
{
	World world;
	AddLayer(world, {0, 0}, 20, 5, 3);
	const auto tool = engine::editor::TileLayerTool(2);
	CHECK(engine::editor::PaletteOf(tool, world).size() == 2);
}
