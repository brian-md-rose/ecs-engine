#pragma once
#include "editor/gridtool.hpp"

namespace engine::editor
{
	// Adds map objects to a tile map's GridTool: two more palette entries after the tiles, "Warp" and "Spawn point",
	// that put a maps::Warp or maps::SpawnPoint on the clicked cell (a new entity with a Name, facing down; set its
	// target and name in the Inspector). Warps and spawn points already in the scene are shown as markers on the
	// Viewport, with an arrow for the way they face (a warp shows the way it leaves the actor). Grid actors (NPCs) are
	// shown the same way, in green, but not placed by the palette: a game creates them from its own prefabs, and sets
	// their cell and facing in the Inspector.
	//
	// Painting an object on a cell that already has one of that kind moves nothing and adds nothing. The eraser
	// removes the objects on a cell along with its tile. Copy, Stamp and Fill look at tiles only, so they never copy
	// an object (its target would be lost).
	[[nodiscard]] GridTool WithMapObjects(GridTool base);
} // namespace engine::editor
