#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ecs/entity.hpp"
#include "grid/direction.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::ecs
{
	class Registry;
}

// Finding a way across a tile map, and seeing along it: A* over the map's flags, and the straight lines a trainer or
// a guard looks along. Everything reads the map the way grid::GridActor moves on it (tilemap::CellFlags, one-way
// ledges, solid edges), so a path found here is a path an actor can walk. Tangle Run's enemy AI (ai.lua) has its own path search.
//
//     const auto path = grid::FindPath(world.registry, grid::CellOf(npc), target);
//     if (!path.empty()) grid::Request(world.registry, npc, grid::DirectionTo(grid::CellOf(npc), path.front()));
//
//     if (grid::SeesInFacing(world.registry, grid::CellOf(trainer), trainer.facing, 5, grid::CellOf(player)))
//         StartBattle();
namespace engine::grid
{
	struct PathOptions
	{
		// Flags that stop the walker, as GridActor::blockedBy (solid and water by default).
		std::uint32_t blockedBy = tilemap::kSolid | tilemap::kWater;
		// Cells examined before giving up, so a goal walled off in a big map costs a bounded search. The default
		// covers a 64 x 64 map.
		std::size_t maxVisited = 4096;
		// Treat cells held by a solid GridActor (other than `ignore`) as blocked, so a path goes round a
		// standing NPC. The goal itself is still allowed.
		bool avoidActors = false;
		ecs::Entity ignore = ecs::Entity::Null; // the walker itself, when avoidActors is on
		// End on a cell next to `to` instead of on it: for walking up to an NPC or a sign, whose own cell the
		// walker cannot enter. The cell it ends on is the nearest one, entered the way FindPath would.
		bool reachAdjacent = false;
	};

	// The shortest way (4 directions, every step costs one) from `from` to `to`: the cells to step on, in order, not
	// including `from` and ending on `to` (or next to it with reachAdjacent). Empty if from is to (or already next
	// to it with reachAdjacent), if no way exists, or if maxVisited cells were not enough. A goal the walker cannot
	// enter (a solid tile) has no path unless reachAdjacent is on.
	[[nodiscard]] std::vector<tilemap::Cell> FindPath(ecs::Registry& registry, tilemap::Cell from, tilemap::Cell to,
	                                                  const PathOptions& options = {});

	// The way to face to step from `from` to the cell next to it `to`; None if they are the same or not next to each
	// other.
	[[nodiscard]] Direction DirectionTo(tilemap::Cell from, tilemap::Cell to) noexcept;

	// The cells of a straight line from a to b, both included, in order (Bresenham, so a diagonal steps one way and
	// then the other without gaps).
	[[nodiscard]] std::vector<tilemap::Cell> LineCells(tilemap::Cell a, tilemap::Cell b);

	// Whether nothing in between blocks the view from `from` to `to`: no cell strictly between them (on the
	// LineCells line) has a flag in `opaque`. The two ends themselves are not looked at.
	[[nodiscard]] bool HasLineOfSight(ecs::Registry& registry, tilemap::Cell from, tilemap::Cell to,
	                                  std::uint32_t opaque = tilemap::kSolid);

	// The cells seen from `from` looking `facing`: up to `range` cells in a straight line, nearest first, stopping
	// before the first cell with a flag in `opaque` (a wall, a tree). Empty for None or a range below 1. The cell
	// the view stops at is not included.
	[[nodiscard]] std::vector<tilemap::Cell> CellsInFacing(ecs::Registry& registry, tilemap::Cell from,
	                                                       Direction facing, int range,
	                                                       std::uint32_t opaque = tilemap::kSolid);

	// Whether `target` is one of CellsInFacing: "sees something within N tiles in front of it".
	[[nodiscard]] bool SeesInFacing(ecs::Registry& registry, tilemap::Cell from, Direction facing, int range,
	                                tilemap::Cell target, std::uint32_t opaque = tilemap::kSolid);
} // namespace engine::grid
