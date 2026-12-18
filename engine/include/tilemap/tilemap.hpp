#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ecs/entity.hpp"
#include "graphics/camerafollow.hpp"
#include "graphics/color.hpp"
#include "graphics/image.hpp"
#include "graphics/transform.hpp"

namespace engine::graphics
{
	class SpriteLibrary;
}

namespace engine::ecs
{
	class Registry;
}

// Tile maps for any top-down tile game: a Tileset (the pictures and what each tile means) and
// TileLayer entities that hold a whole layer of tile numbers in one array. A map is several
// TileLayer entities (ground, objects, above the player) with their own draw layers, so a character
// can walk between them. The tile size is data on the Tileset, never a constant.
//
// DrawBatch draws every TileLayer that has a Transform, cutting tiles from the atlas and emitting
// only the cells the camera can see, so a 100 x 100 map costs what the screen shows, not 10,000
// entities. Both components are registered with the type registry (RegisterEngineComponents), so
// scenes save them and the editor's Inspector shows them.
namespace engine::tilemap
{
	// What a cell holds: 0 is empty, and n (1 or more) is the n-th cell of the tileset, counted left
	// to right and top to bottom, so a layer of zeros is an empty layer.
	using TileId = std::int32_t;
	inline constexpr TileId kNoTile = 0;

	// What a tile means to the game, as bits in Tileset::flags. The engine gives the first few
	// meanings; a game uses kFirstGameFlag and above for its own (grass that starts encounters, a
	// door, a sign) and reads them with CellFlags.
	enum TileFlag : std::uint32_t
	{
		kSolid = 1u << 0,      // blocks movement
		kWater = 1u << 1,      // needs swimming, or blocks, as the game decides
		kOneWayUp = 1u << 2,   // can only be entered by moving up (a ledge hopped from below)
		kOneWayDown = 1u << 3, // can only be entered by moving down (a ledge hopped from above)
		kOneWayLeft = 1u << 4,
		kOneWayRight = 1u << 5,
		kFirstGameFlag = 1u << 8
	};

	// A picture of tiles in the atlas and the flags of each. A Tileset is a component on its own
	// entity, and TileLayers point at it, so layers of one map share it and a scene file holds it once.
	struct Tileset
	{
		graphics::PixelRect source{}; // the part of the atlas holding the tiles, in rows of equal cells
		int tileWidth = 0;            // each tile's size in pixels (the size of one map cell)
		int tileHeight = 0;
		// Flags of tile n at index n - 1 (TileFlag and the game's own bits). Tiles past the end have none.
		std::vector<std::uint32_t> flags;
		// Collision shape of tile n at index n - 1, packed (collision::PackShape: kind, then the left and right height of a
		// slope). 0, and tiles past the end, mean no shape of their own: a tile with only kSolid is then a full block.
		std::vector<std::uint32_t> shapes{}; // {} so a designated initializer that leaves it out compiles warning-free
		// Optional: the name of a sprite in a graphics::SpriteLibrary that holds the tiles. ResolveTilesetSprites sets
		// `source` from it, so a scene can say which sprite the tiles are without knowing where the packed atlas put
		// them. Empty keeps `source` as saved.
		std::string sprite{}; // {} so a designated initializer that leaves it out compiles warning-free

		// Tiles per row of source, 0 if the sizes are not set.
		[[nodiscard]] int Columns() const noexcept;
		// Tiles that fit in source.
		[[nodiscard]] int TileCount() const noexcept;
		// Where tile id is in the atlas, or an empty rectangle for no tile or one outside the picture.
		[[nodiscard]] graphics::PixelRect Rect(TileId id) const noexcept;
		[[nodiscard]] std::uint32_t FlagsOf(TileId id) const noexcept;
		// The packed collision shape of tile id, 0 for none.
		[[nodiscard]] std::uint32_t ShapeBitsOf(TileId id) const noexcept;
	};

	// A width x height grid of tiles, row by row, drawn at its entity's Transform (the top-left corner).
	struct TileLayer
	{
		ecs::Entity tileset = ecs::Entity::Null; // the entity with the Tileset
		int width = 0;                           // cells across
		int height = 0;                          // cells down
		std::vector<std::int32_t> tiles;         // width * height TileIds; shorter is read as empty
		std::uint8_t layer = 0;                  // draw layer, as Sprite::layer: above the ground, below the player...
		graphics::Color tint{};
		bool properties = true; // its tiles' flags count in CellFlags (turn off for decoration)
		// Draw each tile in order of its bottom edge together with y-sorted sprites of the same layer (see
		// graphics::YSort), so a character walks behind a tree drawn as tiles and in front of the one below. A
		// tall object is drawn as a column of tiles, and each tile sorts by its own bottom.
		bool ySort = false;
	};

	struct Cell
	{
		int column = 0;
		int row = 0;

		friend bool operator==(const Cell&, const Cell&) = default;
	};

	[[nodiscard]] bool InBounds(const TileLayer& layer, Cell cell) noexcept;
	// The tile at cell, or kNoTile outside the layer or past the end of tiles.
	[[nodiscard]] TileId TileAt(const TileLayer& layer, Cell cell) noexcept;
	// Puts a tile at cell, growing tiles to width * height first. False if cell is outside the layer.
	bool SetTile(TileLayer& layer, Cell cell, TileId id);
	// Makes the layer width x height, keeping the tiles that still fit and filling new cells with kNoTile.
	void ResizeLayer(TileLayer& layer, int width, int height);

	// The cell of a point given relative to the layer's top-left (floors, so negative points are outside).
	[[nodiscard]] Cell CellAt(const Tileset& tileset, graphics::Position local) noexcept;
	// The top-left of cell relative to the layer's top-left.
	[[nodiscard]] graphics::Position CellOrigin(const Tileset& tileset, Cell cell) noexcept;

	// The flags of the tile at cell in one layer (0 for none, or if its tileset is gone).
	[[nodiscard]] std::uint32_t FlagsAt(ecs::Registry& registry, const TileLayer& layer, Cell cell);

	// The flags of one cell of the map: the OR of the flags of that cell in every layer with `properties` on.
	// Every layer is read at the same cell, so a map's layers share one origin and size. A cell outside every
	// such layer reads as kSolid, so nothing walks off the edge of a map.
	[[nodiscard]] std::uint32_t CellFlags(ecs::Registry& registry, Cell cell);

	// Where the map is and how its cells are laid out, read from its first layer with `properties` on (the one
	// with the lowest entity id): the layer's Transform position and its tileset's tile size. Movement uses it to
	// turn cells into positions. Nothing if there is no such layer or its tileset has no tile size.
	struct MapGrid
	{
		graphics::Position origin{};
		int tileWidth = 0;
		int tileHeight = 0;
		int columns = 0;
		int rows = 0;

		// Where the top-left of cell is, in world pixels.
		[[nodiscard]] graphics::Position CellTopLeft(Cell cell) const noexcept
		{
			return {origin.x + static_cast<float>(cell.column * tileWidth),
			        origin.y + static_cast<float>(cell.row * tileHeight)};
		}
	};
	[[nodiscard]] std::optional<MapGrid> FindMapGrid(ecs::Registry& registry);

	// For every Tileset with a `sprite` name, sets `source` to where the library puts that sprite (its first frame, so
	// register a tile strip as one single-frame sprite). Call after a scene loads and again whenever the library is
	// changed (its atlas is repacked). A Tileset whose sprite is not in the library keeps its `source`, and its name
	// is added to `missing` if given. Returns how many tilesets were set.
	std::size_t ResolveTilesetSprites(ecs::Registry& registry, const graphics::SpriteLibrary& library,
	                                  std::vector<std::string>* missing = nullptr);

	// The world rectangle of the map FindMapGrid finds, for FollowCamera's bounds. Nothing without a map.
	[[nodiscard]] std::optional<graphics::CameraBounds> MapBounds(ecs::Registry& registry);

	// Whether the tileset and layer can be drawn: what is wrong, or an empty string.
	[[nodiscard]] const char* Problem(ecs::Registry& registry, const TileLayer& layer);
} // namespace engine::tilemap
