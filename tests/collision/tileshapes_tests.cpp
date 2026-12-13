#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "collision/tileshapes.hpp"
#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using namespace engine::collision;
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	namespace tmap = engine::tilemap;
} // namespace

TEST_CASE("A packed shape unpacks to the same shape", "[collision][tileshapes]")
{
	for (const TileShape shape : {Shapes::Empty(), Shapes::Solid(), Shapes::TopOnly(), Shapes::Slope(0, 16), Shapes::Slope(16, 0),
	                              Shapes::Slope(8, 16), Shapes::Slope(3, 250)})
	{
		CHECK(UnpackShape(PackShape(shape)) == shape);
	}
	CHECK(PackShape(Shapes::Empty()) == 0u);
	CHECK(UnpackShape(0u).kind == ShapeKind::Empty);
}

TEST_CASE("Packing cuts heights to a byte and an unknown kind is empty", "[collision][tileshapes]")
{
	CHECK(UnpackShape(PackShape(Shapes::Slope(9999, -5))) == Shapes::Slope(255, 0));
	CHECK(UnpackShape(0x09U).kind == ShapeKind::Empty); // kind 9 does not exist
	CHECK(UnpackShape(0xFFFFFFFFU).kind == ShapeKind::Empty);
}

TEST_CASE("Solid height by column", "[collision][tileshapes]")
{
	CHECK(SolidHeight(Shapes::Solid(), 5, 16) == 16);
	CHECK(SolidHeight(Shapes::Empty(), 5, 16) == 0);
	CHECK(SolidHeight(Shapes::TopOnly(), 5, 16) == 0);
	CHECK(SolidHeight(Shapes::Slope(0, 16), 0, 0) == 0); // no tile size, no height
}

TEST_CASE("A 45 degree slope rises one pixel a column and falling is its mirror", "[collision][tileshapes]")
{
	for (int column = 0; column < 16; ++column)
	{
		CHECK(SolidHeight(Shapes::Slope(0, 16), column, 16) == column + 1);
		CHECK(SolidHeight(Shapes::Slope(16, 0), column, 16) == 16 - column);
		CHECK(SolidHeight(Shapes::Slope(16, 0), column, 16) == SolidHeight(Shapes::Slope(0, 16), 15 - column, 16));
	}
}

TEST_CASE("Half slopes join into one 2:1 slope", "[collision][tileshapes]")
{
	// 0 to 8 then 8 to 16: heights climb a pixel every two columns, continuing across the join.
	std::vector<int> heights;
	for (int column = 0; column < 16; ++column) heights.push_back(SolidHeight(Shapes::Slope(0, 8), column, 16));
	for (int column = 0; column < 16; ++column) heights.push_back(SolidHeight(Shapes::Slope(8, 16), column, 16));
	for (std::size_t i = 1; i < heights.size(); ++i)
	{
		CHECK(heights[i] >= heights[i - 1]);
		CHECK(heights[i] - heights[i - 1] <= 1); // no step at the join
	}
	CHECK(heights.front() == 0); // the first column of a half slope is under half a pixel
	CHECK(heights.back() == 16);
}

TEST_CASE("Slope heights stay inside the tile", "[collision][tileshapes]")
{
	for (int column = 0; column < 16; ++column)
	{
		const int a = SolidHeight(Shapes::Slope(-40, 90), column, 16);
		CHECK(a >= 0);
		CHECK(a <= 16);
	}
}

TEST_CASE("A grid guards its size and ignores tiles outside it", "[collision][tileshapes]")
{
	TileGrid grid(-3, 2, 0);
	CHECK(grid.Columns() == 0);
	CHECK(grid.TileSize() == 1);
	grid.Set(0, 0, Shapes::Solid()); // nothing to set
	CHECK(grid.At(0, 0) == Shapes::Empty());

	TileGrid sized(4, 3, 16);
	CHECK(sized.PixelWidth() == 64);
	CHECK(sized.PixelHeight() == 48);
	sized.Set(1, 1, Shapes::Solid());
	sized.Set(9, 9, Shapes::Solid());
	sized.Set(-1, 0, Shapes::Solid());
	CHECK(sized.At(1, 1) == Shapes::Solid());
	CHECK(sized.At(9, 9) == Shapes::Empty());
}

TEST_CASE("A box overlaps solid blocks but not empty space or top-only tiles", "[collision][tileshapes]")
{
	TileGrid grid(4, 4, 16);
	grid.Set(1, 2, Shapes::Solid());
	grid.Set(2, 2, Shapes::TopOnly());
	CHECK(grid.Overlaps({16, 32, 16, 16}));   // exactly the block
	CHECK(grid.Overlaps({20, 40, 4, 4}));     // inside it
	CHECK_FALSE(grid.Overlaps({16, 16, 16, 16})); // above it, touching
	CHECK_FALSE(grid.Overlaps({0, 32, 16, 16}));  // beside it, touching
	CHECK_FALSE(grid.Overlaps({32, 32, 16, 16})); // the top-only tile
	CHECK_FALSE(grid.Overlaps({0, 0, 0, 0}));     // no size
}

TEST_CASE("The space left and right of the grid is wall, above and below is open", "[collision][tileshapes]")
{
	const TileGrid grid(4, 4, 16);
	CHECK(grid.Overlaps({-1, 0, 4, 4}));
	CHECK(grid.Overlaps({62, 0, 4, 4}));
	CHECK(grid.Overlaps({-5, -100, 4, 4})); // wall at every height
	CHECK_FALSE(grid.Overlaps({10, -40, 4, 4}));
	CHECK_FALSE(grid.Overlaps({10, 200, 4, 4}));
}

TEST_CASE("A slope is solid under its surface line only", "[collision][tileshapes]")
{
	TileGrid grid(2, 2, 16);
	grid.Set(0, 1, Shapes::Slope(0, 16)); // rises left to right in row 1 (y 16 to 32)
	// Column 3 of the tile has height 4: solid from y = 32 - 4 = 28 down.
	CHECK_FALSE(grid.Overlaps({3, 24, 1, 4}));  // y 24 to 28: just above the surface
	CHECK(grid.Overlaps({3, 24, 1, 5}));        // reaches y 28
	// Column 12 has height 13: solid from y = 19.
	CHECK_FALSE(grid.Overlaps({12, 15, 1, 4})); // y 15 to 19
	CHECK(grid.Overlaps({12, 15, 1, 5}));
	// A wide box above the slope touches it where it is highest.
	CHECK(grid.Overlaps({0, 10, 16, 7}));       // y 10 to 17 reaches the surface (y 16) at the right end
	CHECK_FALSE(grid.Overlaps({0, 10, 16, 6})); // y 10 to 16 does not
}

TEST_CASE("Boxes with negative coordinates use the right tiles", "[collision][tileshapes]")
{
	TileGrid grid(2, 2, 16);
	grid.Set(0, 0, Shapes::Solid());
	CHECK_FALSE(grid.Overlaps({0, -10, 4, 10})); // above the grid, touching row 0
	CHECK(grid.Overlaps({0, -10, 4, 11}));       // one pixel into row 0
}

TEST_CASE("TopOnlyUnder finds a platform under a box resting on a tile boundary", "[collision][tileshapes]")
{
	TileGrid grid(4, 4, 16);
	grid.Set(2, 2, Shapes::TopOnly());
	CHECK(grid.TopOnlyUnder({32, 16, 16, 16}));  // bottom at 32, platform at row 2
	CHECK(grid.TopOnlyUnder({40, 24, 4, 8}));    // bottom at 32, any column over it
	CHECK_FALSE(grid.TopOnlyUnder({32, 15, 16, 16})); // bottom at 31: not on a boundary
	CHECK_FALSE(grid.TopOnlyUnder({0, 16, 16, 16}));  // nothing under it
	CHECK_FALSE(grid.TopOnlyUnder({32, 16, 0, 16}));  // no width
}

namespace
{
	// A map of `columns` x `rows` cells, 16 pixels square, with the given tileset data.
	Entity MakeMap(Registry& registry, int columns, int rows, std::vector<std::int32_t> tiles,
	               std::vector<std::uint32_t> flags, std::vector<std::uint32_t> shapes, int tileHeight = 16,
	               bool properties = true)
	{
		const Entity tileset = registry.Create();
		tmap::Tileset set;
		set.source = {0, 0, 64, 16};
		set.tileWidth = 16;
		set.tileHeight = tileHeight;
		set.flags = std::move(flags);
		set.shapes = std::move(shapes);
		registry.Add<tmap::Tileset>(tileset, set);
		const Entity layer = registry.Create();
		registry.Add<engine::graphics::Transform>(layer, engine::graphics::Transform{});
		tmap::TileLayer tl;
		tl.tileset = tileset;
		tl.width = columns;
		tl.height = rows;
		tl.tiles = std::move(tiles);
		tl.properties = properties;
		registry.Add<tmap::TileLayer>(layer, tl);
		return layer;
	}
} // namespace

TEST_CASE("A grid is built from a map's tile shapes and flags", "[collision][tileshapes]")
{
	Registry registry;
	// Tile 1: no shape, solid flag (a block). Tile 2: a 45 degree slope. Tile 3: top-only. Tile 4: nothing.
	MakeMap(registry, 3, 2, {0, 2, 3, 1, 4, 0}, {tmap::kSolid, 0, 0, 0},
	        {0, PackShape(Shapes::Slope(0, 16)), PackShape(Shapes::TopOnly()), 0});
	TileGrid grid;
	REQUIRE(BuildTileGrid(registry, grid));
	CHECK(grid.Columns() == 3);
	CHECK(grid.Rows() == 2);
	CHECK(grid.TileSize() == 16);
	CHECK(grid.At(0, 0) == Shapes::Empty());
	CHECK(grid.At(1, 0) == Shapes::Slope(0, 16));
	CHECK(grid.At(2, 0) == Shapes::TopOnly());
	CHECK(grid.At(0, 1) == Shapes::Solid());
	CHECK(grid.At(1, 1) == Shapes::Empty());
}

TEST_CASE("A cell takes the strongest shape of the layers that count", "[collision][tileshapes]")
{
	Registry registry;
	MakeMap(registry, 1, 1, {1}, {0, 0}, {PackShape(Shapes::TopOnly()), PackShape(Shapes::Solid())});
	MakeMap(registry, 1, 1, {2}, {0, 0}, {PackShape(Shapes::TopOnly()), PackShape(Shapes::Solid())});
	MakeMap(registry, 1, 1, {2}, {0, 0}, {PackShape(Shapes::TopOnly()), PackShape(Shapes::Slope(0, 16))}, 16, false);
	TileGrid grid;
	REQUIRE(BuildTileGrid(registry, grid));
	CHECK(grid.At(0, 0) == Shapes::Solid()); // the third layer is decoration, and does not count
}

TEST_CASE("No map, or tiles that are not square, leave the grid alone", "[collision][tileshapes]")
{
	TileGrid grid(2, 2, 8);
	{
		Registry registry;
		CHECK_FALSE(BuildTileGrid(registry, grid));
	}
	{
		Registry registry;
		MakeMap(registry, 2, 2, {1, 1, 1, 1}, {tmap::kSolid}, {}, 24);
		CHECK_FALSE(BuildTileGrid(registry, grid));
	}
	CHECK(grid.Columns() == 2);
	CHECK(grid.TileSize() == 8);
}

TEST_CASE("Layers at another origin or tile size are skipped", "[collision][tileshapes]")
{
	Registry registry;
	MakeMap(registry, 1, 1, {1}, {0}, {0});                // the map: an empty cell, at the origin
	const Entity moved = MakeMap(registry, 1, 1, {1}, {tmap::kSolid}, {}); // solid, but offset
	registry.GetComponent<engine::graphics::Transform>(moved).position = {16.0F, 0.0F};
	MakeMap(registry, 1, 1, {1}, {tmap::kSolid}, {}, 8);     // solid, but a different tile size
	TileGrid grid;
	REQUIRE(BuildTileGrid(registry, grid));
	CHECK(grid.At(0, 0) == Shapes::Empty());
	CHECK(grid.OriginX() == 0.0F);
}
