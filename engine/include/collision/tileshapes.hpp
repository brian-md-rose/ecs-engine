#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine::ecs
{
	class Registry;
}

// Collision shapes of map tiles for side-on movement: a full block, a platform you stand on from above, and slopes.
// Whole pixels throughout, so a body's position never depends on floating-point rounding. See docs/collision.md.
namespace engine::collision
{
	// An axis-aligned box in whole pixels: top-left and size. Touching edges do not overlap.
	struct PixelBox
	{
		int x = 0;
		int y = 0;
		int w = 0;
		int h = 0;

		[[nodiscard]] constexpr int Right() const noexcept { return x + w; }   // one past the last column
		[[nodiscard]] constexpr int Bottom() const noexcept { return y + h; }  // one past the last row
		[[nodiscard]] constexpr PixelBox Moved(int dx, int dy) const noexcept { return {x + dx, y + dy, w, h}; }
		friend constexpr bool operator==(const PixelBox&, const PixelBox&) = default;
	};

	[[nodiscard]] constexpr bool Overlaps(const PixelBox& a, const PixelBox& b) noexcept
	{
		return a.x < b.Right() && b.x < a.Right() && a.y < b.Bottom() && b.y < a.Bottom();
	}

	enum class ShapeKind : std::uint8_t
	{
		Empty,
		Solid,   // a full block
		TopOnly, // a platform: stood on from above, passed through from below and the sides
		Slope    // solid under a straight line from leftHeight to rightHeight
	};

	// The collision shape of a tile. A slope gives its surface height at each end, in pixels up from the tile's
	// bottom (0 to the tile size): 0 to size is a 45 degree rise, 0 to size/2 and size/2 to size are the two halves of
	// a 2:1 rise. Slopes are solid from every side.
	struct TileShape
	{
		ShapeKind kind = ShapeKind::Empty;
		int leftHeight = 0;
		int rightHeight = 0;
		friend constexpr bool operator==(const TileShape&, const TileShape&) = default;
	};

	// The usual shapes.
	struct Shapes
	{
		static constexpr TileShape Empty() noexcept { return {}; }
		static constexpr TileShape Solid() noexcept { return {ShapeKind::Solid, 0, 0}; }
		static constexpr TileShape TopOnly() noexcept { return {ShapeKind::TopOnly, 0, 0}; }
		static constexpr TileShape Slope(int left, int right) noexcept { return {ShapeKind::Slope, left, right}; }
	};

	// A shape in one number, as a Tileset stores it (Tileset::shapes): kind in bits 0 to 7, left height in 8 to 15 and
	// right height in 16 to 23. Heights above 255 are cut to 255. 0 is Empty, so a missing entry means no shape.
	[[nodiscard]] std::uint32_t PackShape(const TileShape& shape) noexcept;
	// The shape of a packed number. An unknown kind reads as Empty.
	[[nodiscard]] TileShape UnpackShape(std::uint32_t packed) noexcept;

	// How many pixels of column `column` (0 to tileSize - 1) are solid, counted up from the tile's bottom: the whole
	// tile for Solid, none for Empty and TopOnly. A slope is measured at the middle of the column and rounded half up,
	// so a falling slope is the exact mirror of a rising one, and heights are kept inside 0 to tileSize.
	[[nodiscard]] int SolidHeight(const TileShape& shape, int column, int tileSize) noexcept;

	// A grid of tile shapes: what a mover collides with. Outside the grid, the space to the left and right is solid
	// wall at every height; above and below is open (a game decides what falling out means).
	class TileGrid
	{
		int tileSize = 16;
		int columns = 0;
		int rows = 0;
		std::vector<TileShape> cells;
		float originX = 0.0F;
		float originY = 0.0F;

	public:
		TileGrid() = default;
		// A columns x rows grid of tiles `size` pixels square, all Empty. A size below 1 or a negative count is
		// raised to 1 or 0.
		TileGrid(int columnCount, int rowCount, int size);

		[[nodiscard]] int TileSize() const noexcept { return tileSize; }
		// World position of the map's top-left corner (BuildTileGrid sets it); grid pixels are world minus this.
		[[nodiscard]] float OriginX() const noexcept { return originX; }
		[[nodiscard]] float OriginY() const noexcept { return originY; }
		void SetOrigin(float x, float y) noexcept { originX = x; originY = y; }
		[[nodiscard]] int Columns() const noexcept { return columns; }
		[[nodiscard]] int Rows() const noexcept { return rows; }
		[[nodiscard]] int PixelWidth() const noexcept { return columns * tileSize; }
		[[nodiscard]] int PixelHeight() const noexcept { return rows * tileSize; }

		// Sets a tile; outside the grid it does nothing.
		void Set(int column, int row, const TileShape& shape);
		// The shape at a tile; Empty outside the grid.
		[[nodiscard]] TileShape At(int column, int row) const noexcept;

		// Whether any solid pixel (blocks and slopes, not TopOnly) is inside box, or box is past the left or right edge.
		[[nodiscard]] bool Overlaps(const PixelBox& box) const noexcept;
		// Whether a box standing with its bottom exactly on a tile boundary would rest on a TopOnly tile directly
		// under it: used with the box's bottom edge, to land on a platform a body fell onto.
		[[nodiscard]] bool TopOnlyUnder(const PixelBox& box) const noexcept;
	};

	// Fills `grid` from the map: the first tile layer with properties on gives the size and origin (see
	// tilemap::FindMapGrid; layers at another origin or tile size are skipped), and each cell takes the strongest shape among the layers with properties on (Solid, then
	// Slope, then TopOnly). A tile's shape is its Tileset::shapes entry when there is one, and a Solid block when it
	// has only the kSolid flag. Returns false, leaving `grid` untouched, if there is no map or its tiles are not square.
	bool BuildTileGrid(ecs::Registry& registry, TileGrid& grid);
} // namespace engine::collision
