#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstdint>

#include "ecs/entity.hpp"
#include "grid/direction.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::ecs
{
	class Registry;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

// Tile-stepping movement for characters in a top-down tile game: a GridActor stands on a cell of the tile map
// and moves one cell at a time, the way Pokemon or Zelda characters walk, with facing, bumping into things, and
// one-way ledges. The map is the tilemap::TileLayer entities (docs/tilemap.md); the tile size comes from their
// tileset, never from a constant here.
//
// A game asks for a step with Request (from input or from an AI) each fixed update and runs
// UpdateGridActors, or adds GridActorSystem to its Update phase. The actor's Transform follows, so
// graphics::Interpolation draws it smoothly between updates. Tangle Run's own continuous, Pac-Man style movement
// (game/gridmovement.hpp) is separate and unchanged.
namespace engine::grid
{
	// A character on a tile map: where it stands and how it moves. These are the settings a scene saves; nothing here
	// changes while the game runs except column, row and facing, which the system moves as the actor steps. Place it
	// with column and row; the system keeps its Transform on its cell. What changes every update (the step asked for,
	// what happened, the step in progress) is in GridMotion.
	struct GridActor
	{
		int column = 0; // the cell it stands on, or the one it is leaving while it steps
		int row = 0;
		Direction facing = Direction::Down;
		float speed = 4.0f;    // cells per second walking
		float runSpeed = 8.0f; // cells per second while running
		bool solid = true;     // other actors cannot step onto its cell (or the one it is stepping to)
		// Flags (tilemap::TileFlag, and the game's own) that stop this actor. A swimmer clears kWater.
		std::uint32_t blockedBy = tilemap::kSolid | tilemap::kWater;
	};

	// Component (runtime, not saved in scenes): the moving part of a GridActor. It is added to an actor by Request
	// (registry form) or by UpdateGridActors, so an actor that has never moved has none and counts as standing.
	// Which side writes what is the point of the split:
	//   - the game writes `wanted` and `running`, through Request, each update before UpdateGridActors;
	//   - UpdateGridActors writes the rest, and the game only reads it.
	struct GridMotion
	{
		// Written by the game; the system clears `wanted` each update.
		Direction wanted = Direction::None; // the way to step, or None to stand
		bool running = false;               // use runSpeed

		// Written by the system, valid after UpdateGridActors until the next one.
		bool bumped = false;  // the step that was asked for was blocked (facing still turned that way)
		bool arrived = false; // it finished a step into a new cell during this update
		Direction stepping = Direction::None; // the step in progress, None when standing
		float progress = 0.0f;                // 0 to 1 through the step
	};

	// Asks for a step in direction (None to stand still). Held input calls it every update.
	constexpr void Request(GridMotion& motion, Direction direction, bool run = false) noexcept
	{
		motion.wanted = direction;
		motion.running = run;
	}

	// The same for an entity with a GridActor, adding its GridMotion if it has none. Does nothing for an entity
	// without a GridActor. Do not call it inside Each over GridMotion or GridActor (it may add a component).
	void Request(ecs::Registry& registry, ecs::Entity entity, Direction direction, bool run = false);

	// The entity's GridMotion, or a standing one (all defaults) if it has none.
	[[nodiscard]] GridMotion MotionOf(ecs::Registry& registry, ecs::Entity entity);

	// The cell one step from (column, row) in direction.
	[[nodiscard]] constexpr tilemap::Cell Neighbour(tilemap::Cell cell, Direction direction) noexcept
	{
		switch (direction)
		{
		case Direction::Up:
			return {cell.column, cell.row - 1};
		case Direction::Down:
			return {cell.column, cell.row + 1};
		case Direction::Left:
			return {cell.column - 1, cell.row};
		case Direction::Right:
			return {cell.column + 1, cell.row};
		case Direction::None:
			break;
		}
		return cell;
	}

	// The cell the actor is on (or leaving), and the one in front of it: where Interact would look (a sign, an
	// NPC to talk to). While stepping, "in front" is the cell after the one it is stepping into.
	[[nodiscard]] constexpr tilemap::Cell CellOf(const GridActor& actor) noexcept
	{
		return {actor.column, actor.row};
	}
	[[nodiscard]] constexpr tilemap::Cell CellInFront(const GridActor& actor, const GridMotion& motion) noexcept
	{
		const tilemap::Cell from =
		    motion.stepping == Direction::None ? CellOf(actor) : Neighbour(CellOf(actor), motion.stepping);
		return Neighbour(from, actor.facing);
	}

	// Whether the map's flags let an actor with `blockedBy` step into `target` moving in direction: not blocked
	// by a flag, and a cell with one-way flags is entered only from the way they allow. Cells outside the map are
	// solid. Does not look at other actors.
	[[nodiscard]] bool CanEnterCell(ecs::Registry& registry, tilemap::Cell target, Direction direction,
	                                std::uint32_t blockedBy);

	// The solid actor standing on or stepping into cell, other than `except`, or Null.
	[[nodiscard]] ecs::Entity ActorAt(ecs::Registry& registry, tilemap::Cell cell,
	                                  ecs::Entity except = ecs::Entity::Null);

	// Whether entity could start a step in direction now: the map allows it and no other solid actor is on or
	// stepping into that cell.
	[[nodiscard]] bool CanStep(ecs::Registry& registry, ecs::Entity entity, Direction direction);

	// Moves every GridActor for `seconds`: starts the step it was asked for if it can (turning to face that way
	// either way, and setting `bumped` if it cannot), advances steps in progress, carries leftover time into the next
	// step while the same way is still asked for, and puts each actor's Transform (if it has one) on its cell, slid
	// along the step. Does nothing to Transforms if the world has no tile map. Clears `wanted`.
	//
	// It covers speed * seconds cells of path whether taken in one call or many, so a slow frame does not change
	// where a held key ends up.
	void UpdateGridActors(ecs::Registry& registry, float seconds);

	// UpdateGridActors for a Scheduler: add it to Phase::Update, after the systems that Request steps.
	void GridActorSystem(ecs::World& world, const ecs::FrameContext& context);

	// Puts entity's Transform (if it has one) on its actor's cell, as UpdateGridActors does, without moving any
	// actor or consuming any request. For placing one actor (a warp, a respawn). Does nothing without a tile map.
	void SnapActorToCell(ecs::Registry& registry, ecs::Entity entity);

	// Where a standing or stepping actor is, in world pixels (its cell's top-left, moved along the step), for a map
	// laid out as grid.
	[[nodiscard]] graphics::Position ActorPosition(const tilemap::MapGrid& grid, const GridActor& actor,
	                                               const GridMotion& motion) noexcept;

	// The middle of the actor's cell (moved along its step): what a camera follows.
	[[nodiscard]] graphics::Position ActorCentre(const tilemap::MapGrid& grid, const GridActor& actor,
	                                             const GridMotion& motion) noexcept;
} // namespace engine::grid
