#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <string>
#include <vector>

#include "core/json.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/typeregistry.hpp"
#include "graphics/camera.hpp"
#include "graphics/clip.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/sprite.hpp"
#include "graphics/spritelibrary.hpp"
#include "graphics/transform.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	using engine::graphics::Camera;
	using engine::graphics::DrawBatch;
	using engine::graphics::Position;
	using engine::graphics::Transform;
	using namespace engine::tilemap;

	// A 4 x 2 tileset of 20 px tiles at (100, 0) in the atlas: tile 1 is the top-left cell.
	Tileset MakeTileset(int tileSize = 20)
	{
		return {.source = {100, 0, tileSize * 4, tileSize * 2},
		        .tileWidth = tileSize,
		        .tileHeight = tileSize,
		        .flags = {0, kSolid, kWater | kFirstGameFlag}};
	}

	Entity AddMap(Registry& registry, int width, int height, int tileSize = 20, std::uint8_t drawLayer = 0)
	{
		const Entity tileset = registry.Create();
		registry.Add<Tileset>(tileset, MakeTileset(tileSize));
		const Entity entity = registry.Create();
		registry.Add<Transform>(entity, Position{0.0f, 0.0f});
		TileLayer layer{.tileset = tileset, .tiles = {}, .layer = drawLayer};
		ResizeLayer(layer, width, height);
		registry.Add<TileLayer>(entity, std::move(layer));
		return entity;
	}

	engine::graphics::BatchSettings Settings(int width, int height, Position at = {})
	{
		return {.camera = {.logicalWidth = width, .logicalHeight = height, .position = at},
		        .atlasWidth = 256,
		        .atlasHeight = 256};
	}
} // namespace

TEST_CASE("A tileset finds tiles by number, left to right and top to bottom", "[tilemap]")
{
	const Tileset tileset = MakeTileset();
	CHECK(tileset.Columns() == 4);
	CHECK(tileset.TileCount() == 8);
	CHECK(tileset.Rect(1) == engine::graphics::PixelRect{100, 0, 20, 20});
	CHECK(tileset.Rect(4) == engine::graphics::PixelRect{160, 0, 20, 20});
	CHECK(tileset.Rect(5) == engine::graphics::PixelRect{100, 20, 20, 20});
	CHECK(tileset.Rect(0).width == 0);
	CHECK(tileset.Rect(9).width == 0);
	CHECK(tileset.Rect(-1).width == 0);
}

TEST_CASE("A tileset's flags are per tile and zero past the list", "[tilemap]")
{
	const Tileset tileset = MakeTileset();
	CHECK(tileset.FlagsOf(1) == 0);
	CHECK(tileset.FlagsOf(2) == kSolid);
	CHECK((tileset.FlagsOf(3) & kFirstGameFlag) != 0);
	CHECK(tileset.FlagsOf(8) == 0);
	CHECK(tileset.FlagsOf(kNoTile) == 0);
}

TEST_CASE("A tileset without a tile size has no tiles and does not divide by zero", "[tilemap]")
{
	const Tileset tileset{.source = {0, 0, 64, 64}, .flags = {}};
	CHECK(tileset.Columns() == 0);
	CHECK(tileset.TileCount() == 0);
	CHECK(tileset.Rect(1).width == 0);
}

TEST_CASE("Tiles are set and read by cell, and outside the layer reads empty", "[tilemap]")
{
	TileLayer layer;
	ResizeLayer(layer, 3, 2);
	CHECK(layer.tiles.size() == 6);
	CHECK(SetTile(layer, {2, 1}, 5));
	CHECK(TileAt(layer, {2, 1}) == 5);
	CHECK(TileAt(layer, {0, 0}) == kNoTile);
	CHECK_FALSE(SetTile(layer, {3, 0}, 1));
	CHECK_FALSE(SetTile(layer, {0, -1}, 1));
	CHECK(TileAt(layer, {-1, 0}) == kNoTile);
	CHECK(TileAt(layer, {0, 2}) == kNoTile);
}

TEST_CASE("A layer with too few tiles reads the rest as empty and grows when set", "[tilemap]")
{
	TileLayer layer{.width = 4, .height = 4, .tiles = {1, 2}};
	CHECK(TileAt(layer, {1, 0}) == 2);
	CHECK(TileAt(layer, {3, 3}) == kNoTile);
	CHECK(SetTile(layer, {3, 3}, 7));
	CHECK(layer.tiles.size() == 16);
	CHECK(TileAt(layer, {1, 0}) == 2);
}

TEST_CASE("Resizing a layer keeps the tiles that still fit", "[tilemap]")
{
	TileLayer layer;
	ResizeLayer(layer, 3, 3);
	SetTile(layer, {0, 0}, 1);
	SetTile(layer, {2, 2}, 9);
	SetTile(layer, {1, 0}, 4);
	ResizeLayer(layer, 2, 4);
	CHECK(layer.tiles.size() == 8);
	CHECK(TileAt(layer, {0, 0}) == 1);
	CHECK(TileAt(layer, {1, 0}) == 4);
	CHECK(TileAt(layer, {1, 2}) == kNoTile);
	ResizeLayer(layer, -3, 2);
	CHECK(layer.width == 0);
	CHECK(layer.tiles.empty());
}

TEST_CASE("Cells and points convert using the tileset's tile size, whatever it is", "[tilemap]")
{
	for (const int size : {16, 20, 40})
	{
		const Tileset tileset = MakeTileset(size);
		const auto f = static_cast<float>(size);
		CHECK(CellAt(tileset, {f * 2.0f + 1.0f, f * 3.0f - 1.0f}) == Cell{2, 2});
		CHECK(CellAt(tileset, {-1.0f, -0.5f}) == Cell{-1, -1});
		CHECK(CellOrigin(tileset, {2, 3}).x == f * 2.0f);
		CHECK(CellOrigin(tileset, {2, 3}).y == f * 3.0f);
	}
}

TEST_CASE("Cell flags combine the layers that count and treat outside as solid", "[tilemap]")
{
	Registry registry;
	const Entity ground = AddMap(registry, 3, 3);
	const Entity objects = AddMap(registry, 3, 3);
	auto& groundLayer = registry.GetComponent<TileLayer>(ground);
	auto& objectLayer = registry.GetComponent<TileLayer>(objects);
	SetTile(groundLayer, {1, 1}, 3); // water + game flag
	SetTile(objectLayer, {1, 1}, 2); // solid
	SetTile(objectLayer, {2, 2}, 2); // solid, but the layer is decoration
	objectLayer.properties = false;

	CHECK(CellFlags(registry, {1, 1}) == (kWater | kFirstGameFlag));
	CHECK(CellFlags(registry, {2, 2}) == 0);
	objectLayer.properties = true;
	CHECK(CellFlags(registry, {1, 1}) == (kSolid | kWater | kFirstGameFlag));
	CHECK(CellFlags(registry, {-1, 0}) == kSolid);
	CHECK(CellFlags(registry, {3, 0}) == kSolid);
}

TEST_CASE("A layer without a tileset has no flags and reports a problem", "[tilemap]")
{
	Registry registry;
	const Entity entity = registry.Create();
	registry.Add<TileLayer>(entity, TileLayer{.width = 1, .height = 1, .tiles = {1}});
	const auto& layer = registry.GetComponent<TileLayer>(entity);
	CHECK(FlagsAt(registry, layer, {0, 0}) == 0);
	CHECK(std::string(Problem(registry, layer)).find("tileset") != std::string::npos);
	CHECK(Problem(registry, registry.GetComponent<TileLayer>(AddMap(registry, 2, 2)))[0] == '\0');
}

TEST_CASE("A tile layer draws one quad per filled cell, cut from the tileset", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 4, 4);
	auto& layer = registry.GetComponent<TileLayer>(map);
	SetTile(layer, {0, 0}, 1);
	SetTile(layer, {1, 0}, 5);
	SetTile(layer, {3, 3}, 8);

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	REQUIRE(batch.ItemCount() == 3);
	const auto vertices = batch.Vertices();
	REQUIRE(vertices.size() == 12);
	// Tile 5 is the second cell drawn: x = 20, source (100, 20) in a 256 x 256 atlas.
	CHECK(vertices[4].position.x == 20.0f);
	CHECK(vertices[4].position.y == 0.0f);
	CHECK(vertices[4].uv.x == 100.0f / 256.0f);
	CHECK(vertices[4].uv.y == 20.0f / 256.0f);
	CHECK(vertices[8].position.x == 60.0f);
	CHECK(vertices[8].position.y == 60.0f);
}

TEST_CASE("A big layer emits only the cells the camera shows", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 100, 100);
	auto& layer = registry.GetComponent<TileLayer>(map);
	for (int row = 0; row < 100; ++row)
		for (int column = 0; column < 100; ++column)
			SetTile(layer, {column, row}, 1);

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360)); // 32 x 18 cells of 20 px
	CHECK(batch.ItemCount() == 32 * 18);

	batch.Build(registry, Settings(640, 360, {50.0f, 50.0f})); // scrolled by 2.5 cells: one more column and row
	CHECK(batch.ItemCount() == 33 * 19);

	batch.Build(registry, Settings(640, 360, {5000.0f, 0.0f})); // past the map's right edge
	CHECK(batch.ItemCount() == 0);
}

TEST_CASE("Tiles scale with the camera zoom and follow the tile size of the tileset", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 2, 1, 16);
	SetTile(registry.GetComponent<TileLayer>(map), {1, 0}, 1);
	auto settings = Settings(320, 180);
	settings.camera.zoom = 2;

	DrawBatch batch;
	batch.Build(registry, settings);
	REQUIRE(batch.ItemCount() == 1);
	CHECK(batch.Vertices()[0].position.x == 32.0f);
	CHECK(batch.Vertices()[1].position.x == 64.0f);
}

TEST_CASE("Tile layers draw in their own layer order among sprites", "[tilemap][batch]")
{
	Registry registry;
	const Entity above = AddMap(registry, 1, 1, 20, 5);
	const Entity below = AddMap(registry, 1, 1, 20, 1);
	SetTile(registry.GetComponent<TileLayer>(above), {0, 0}, 1);
	SetTile(registry.GetComponent<TileLayer>(below), {0, 0}, 2);

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	REQUIRE(batch.ItemCount() == 2);
	CHECK(batch.Vertices()[0].uv.x == 120.0f / 256.0f); // tile 2 (the lower layer) first
	CHECK(batch.Vertices()[4].uv.x == 100.0f / 256.0f);
}

TEST_CASE("A layer with a broken tileset or no atlas draws nothing", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 2, 2);
	SetTile(registry.GetComponent<TileLayer>(map), {0, 0}, 1);
	DrawBatch batch;
	batch.Build(registry, Camera{.logicalWidth = 640, .logicalHeight = 360}); // shapes only
	CHECK(batch.ItemCount() == 0);

	registry.GetComponent<TileLayer>(map).tileset = Entity::Null;
	batch.Build(registry, Settings(640, 360));
	CHECK(batch.ItemCount() == 0);
}

TEST_CASE("Tilesets and tile layers survive a scene round trip with the tileset reference remapped", "[tilemap][scene]")
{
	engine::ecs::TypeRegistry types;
	engine::ecs::RegisterEngineComponents(types);
	Registry registry;
	const Entity map = AddMap(registry, 3, 2);
	auto& layer = registry.GetComponent<TileLayer>(map);
	SetTile(layer, {2, 1}, 6);
	layer.layer = 3;
	layer.properties = false;

	engine::ecs::Issues issues;
	const auto scene = engine::ecs::SaveScene(registry, types, issues);
	REQUIRE(issues.Ok());

	Registry loaded;
	loaded.Create(); // so the ids differ from the saved ones
	const auto result = engine::ecs::LoadScene(loaded, types, scene);
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 2);
	const auto& restored = loaded.GetComponent<TileLayer>(result.entities[1]);
	CHECK(restored.width == 3);
	CHECK(TileAt(restored, {2, 1}) == 6);
	CHECK(restored.layer == 3);
	CHECK_FALSE(restored.properties);
	const auto* tileset = loaded.TryGetComponent<Tileset>(restored.tileset);
	REQUIRE(tileset != nullptr);
	CHECK(tileset->tileWidth == 20);
	CHECK(tileset->flags == std::vector<std::uint32_t>{0, kSolid, kWater | kFirstGameFlag});
}

TEST_CASE("A tiles array with a non-number is a load error", "[tilemap][scene]")
{
	engine::ecs::TypeRegistry types;
	engine::ecs::RegisterEngineComponents(types);
	Registry registry;
	const auto scene = engine::core::ParseJson(R"({"format": 1, "entities": [
	    {"id": 1, "components": {"TileLayer": {"width": 1, "height": 1, "tiles": ["x"]}}}]})");
	REQUIRE(scene.value.has_value());
	CHECK_FALSE(engine::ecs::LoadScene(registry, types, *scene.value).Ok());
}

TEST_CASE("A huge or NaN layer position draws nothing and does not overflow", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 10, 10);
	SetTile(registry.GetComponent<TileLayer>(map), {0, 0}, 1);
	DrawBatch batch;
	for (const float x : {1.0e30f, -1.0e30f, std::numeric_limits<float>::infinity(), std::nanf("")})
	{
		registry.GetComponent<Transform>(map).position = {x, 0.0f};
		batch.Build(registry, Settings(640, 360));
		CHECK(batch.ItemCount() == 0);
	}
}

TEST_CASE("A clipped tile layer emits only the cells inside its clip", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 20, 20);
	auto& layer = registry.GetComponent<TileLayer>(map);
	for (int row = 0; row < 20; ++row)
		for (int column = 0; column < 20; ++column)
			SetTile(layer, {column, row}, 1);
	registry.Add<engine::graphics::ClipRect>(map, engine::graphics::ClipRect{.rect = {0, 0, 60, 40}});
	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(batch.ItemCount() == 3 * 2);
}

TEST_CASE("A negative stored tile number draws nothing", "[tilemap][batch]")
{
	Registry registry;
	const Entity map = AddMap(registry, 2, 1);
	registry.GetComponent<TileLayer>(map).tiles = {-4, 1};
	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(batch.ItemCount() == 1);
}

namespace
{
	// The order the sprites and tiles of a built batch were drawn in, as their atlas source x.
	std::vector<float> DrawnU(const DrawBatch& batch)
	{
		std::vector<float> order;
		const auto vertices = batch.Vertices();
		for (std::size_t i = 0; i + 3 < vertices.size(); i += 4)
			order.push_back(vertices[i].uv.x * 256.0f);
		return order;
	}

	Entity AddSprite(Registry& registry, Position at, int sourceX, std::uint8_t layer, bool sorted, float offset = 0.0f)
	{
		const Entity entity = registry.Create();
		registry.Add<Transform>(entity, at);
		registry.Add<engine::graphics::Sprite>(entity,
		                                       engine::graphics::Sprite{.source = {sourceX, 0, 8, 8}, .layer = layer});
		if (sorted) registry.Add<engine::graphics::YSort>(entity, engine::graphics::YSort{.offset = offset});
		return entity;
	}
} // namespace

TEST_CASE("Y-sorted sprites draw lower ones over higher ones, whatever order they were made in",
          "[graphics][batch][ysort]")
{
	Registry registry;
	AddSprite(registry, {10.0f, 50.0f}, 10, 2, true); // lowest on screen: drawn last
	AddSprite(registry, {10.0f, 10.0f}, 20, 2, true);
	AddSprite(registry, {10.0f, 30.0f}, 30, 2, true);

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(DrawnU(batch) == std::vector<float>{20.0f, 30.0f, 10.0f});
}

TEST_CASE("Sprites without YSort in a layer draw before the y-sorted ones, and layers still come first",
          "[graphics][batch][ysort]")
{
	Registry registry;
	AddSprite(registry, {10.0f, 90.0f}, 10, 2, true);
	AddSprite(registry, {10.0f, 90.0f}, 20, 2, false); // plain: first in the layer despite being lowest
	AddSprite(registry, {10.0f, 0.0f}, 30, 3, true);   // a higher layer: after both
	AddSprite(registry, {10.0f, 0.0f}, 40, 1, true);   // a lower layer: before both

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(DrawnU(batch) == std::vector<float>{40.0f, 20.0f, 10.0f, 30.0f});
}

TEST_CASE("The offset moves the sort line up, so a tall sprite sorts by its trunk", "[graphics][batch][ysort]")
{
	Registry registry;
	AddSprite(registry, {10.0f, 20.0f}, 10, 2, true);         // bottom 28
	AddSprite(registry, {10.0f, 40.0f}, 20, 2, true, -30.0f); // bottom 48, but sorts as 18
	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(DrawnU(batch) == std::vector<float>{20.0f, 10.0f});
}

TEST_CASE("A y-sorted tile layer sorts each tile by its bottom edge with y-sorted sprites", "[graphics][batch][ysort]")
{
	Registry registry;
	const Entity map = AddMap(registry, 1, 3, 20, 2);
	auto& layer = registry.GetComponent<TileLayer>(map);
	layer.ySort = true;
	SetTile(layer, {0, 0}, 1);                        // bottom 20
	SetTile(layer, {0, 2}, 2);                        // bottom 60
	AddSprite(registry, {0.0f, 22.0f}, 150, 2, true); // bottom 30: between the two tiles

	DrawBatch batch;
	batch.Build(registry, Settings(640, 360));
	CHECK(DrawnU(batch) == std::vector<float>{100.0f, 150.0f, 120.0f});
}

namespace
{
	engine::tilemap::Tileset MakeTileset(engine::graphics::PixelRect source, const char* sprite)
	{
		engine::tilemap::Tileset tileset;
		tileset.source = source;
		tileset.tileWidth = tileset.tileHeight = 8;
		tileset.sprite = sprite;
		return tileset;
	}
} // namespace

TEST_CASE("ResolveTilesetSprites sets source from the library's sprite", "[tilemap][tileset]")
{
	using namespace engine;
	graphics::SpriteLibrary library;
	graphics::Image strip(96, 8); // 12 tiles of 8 px as one single-frame sprite
	library.Add("tiles", strip);
	library.Add("other", graphics::Image(4, 4));

	ecs::Registry registry;
	const ecs::Entity named = registry.Create();
	registry.Add<tilemap::Tileset>(named, MakeTileset({0, 0, 1, 1}, "tiles"));
	const ecs::Entity plain = registry.Create();
	registry.Add<tilemap::Tileset>(plain, MakeTileset({5, 6, 7, 8}, ""));
	const ecs::Entity lost = registry.Create();
	registry.Add<tilemap::Tileset>(lost, MakeTileset({1, 2, 3, 4}, "gone"));

	std::vector<std::string> missing;
	CHECK(tilemap::ResolveTilesetSprites(registry, library, &missing) == 1);
	const graphics::PixelRect expected = *library.Region("tiles");
	const graphics::PixelRect got = registry.GetComponent<tilemap::Tileset>(named).source;
	CHECK(got.width == 96);
	CHECK(got.height == 8);
	CHECK(got.x == expected.x);
	CHECK(registry.GetComponent<tilemap::Tileset>(named).Columns() == 12);
	CHECK(registry.GetComponent<tilemap::Tileset>(plain).source.x == 5);
	CHECK(registry.GetComponent<tilemap::Tileset>(lost).source.x == 1);
	REQUIRE(missing.size() == 1);
	CHECK(missing[0] == "gone");
}

TEST_CASE("Tileset::sprite survives a scene round trip and resolves again after the library changes", "[tilemap][tileset][scene]")
{
	using namespace engine;
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	Registry registry;
	const Entity entity = registry.Create();
	Tileset saved;
	saved.sprite = "tiles";
	saved.tileWidth = saved.tileHeight = 8;
	saved.source = {1, 2, 3, 4};
	registry.Add<Tileset>(entity, saved);

	ecs::Issues issues;
	const auto scene = ecs::SaveScene(registry, types, issues);
	REQUIRE(issues.Ok());
	Registry loaded;
	const auto result = ecs::LoadScene(loaded, types, scene);
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 1);
	const Entity tilesetEntity = result.entities[0];
	CHECK(loaded.GetComponent<Tileset>(tilesetEntity).sprite == "tiles");

	graphics::SpriteLibrary library;
	library.Add("pad", graphics::Image(20, 8)); // first, so the atlas offsets "tiles" away from 0 as it can
	library.Add("tiles", graphics::Image(96, 8));
	CHECK(ResolveTilesetSprites(loaded, library) == 1);
	const graphics::PixelRect first = loaded.GetComponent<Tileset>(tilesetEntity).source;
	CHECK(first.width == 96);
	CHECK(first.x == library.Region("tiles")->x);
	CHECK(first.y == library.Region("tiles")->y);

	library.Add("tiles", graphics::Image(48, 8)); // the strip is replaced: a new size, maybe a new place
	CHECK(ResolveTilesetSprites(loaded, library) == 1);
	CHECK(loaded.GetComponent<Tileset>(tilesetEntity).source.width == 48);
}
