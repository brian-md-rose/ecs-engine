#pragma once
#include <cstddef>
#include <functional>

#include "ecs/entity.hpp"
#include "ecs/world.hpp"
#include "editor/gridtool.hpp"

namespace engine::editor
{
	// A GridTool that paints a tilemap::TileLayer, so a game with tile maps gets the Viewport's brush, line,
	// rectangle, fill, copy and stamp tools without writing its own. The palette is the tile numbers 1 to
	// the tileset's tile count, read from the layer's tileset each time (so a new sheet or a resized one needs no
	// change here); a tileCount other than 0 fixes it instead. (The tileset's pictures are not drawn in the palette
	// yet, only numbered.) Painting a number the layer's
	// tileset does not have does nothing. Erase puts the empty tile (0).
	//
	// It paints one layer: the one chosen in the Viewport's Layer list (which wins over `pick` once chosen, until that
	// layer is gone), else the one `pick` returns for the edit world, or the TileLayer entity with the lowest
	// id when `pick` is empty or returns a null entity. The grid is the layer's size from its Transform, with
	// cells the size of its tileset's tiles, so a map of any tile size works. There is nothing to refresh, and
	// the scene's problems are the layer's own (a missing tileset, a tiles array of the wrong length).
	[[nodiscard]] GridTool TileLayerTool(std::size_t tileCount = 0, std::function<ecs::Entity(ecs::World&)> pick = {});
} // namespace engine::editor
