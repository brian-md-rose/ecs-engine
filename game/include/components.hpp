#pragma once

#include "core/random.hpp"
#include "grid/direction.hpp"
#include "tilemap.hpp"

namespace game
{
	// Moves an entity along the maze grid, one lane at a time (see gridmovement.hpp).
	//
	// A mover is always on the centre line of a row or a column. tile is the tile it is in, and
	// offset is how far it is from that tile's centre, in tiles, along the axis it moves on:
	// positive towards Right or Down, negative towards Left or Up. A mover leaves a tile when
	// it is half a tile from its centre, so offset stays within [-0.5, 0.5]. A mover that stands
	// still is on a tile's centre: offset is 0 whenever direction is None.
	struct GridMover
	{
		TilePosition tile;
		float offset = 0.0f;
		engine::grid::Direction direction = engine::grid::Direction::None; // the way it is moving; None when stopped
		engine::grid::Direction buffered = engine::grid::Direction::None;  // the way it has been asked to go next
		float speed = 0.0f;                                                // tiles per second
		bool throughDoor = false; // may pass the enemy-house door (enemies going in or out)
	};

	// Tag: moved by the player's controls.
	struct PlayerControlled
	{
	};

	// Where a grid mover starts, and goes back to when a round restarts.
	struct Spawn
	{
		TilePosition tile;
	};

	// Tag: an enemy. It catches the player by reaching the player's tile (see CollisionSystem).
	struct Enemy
	{
	};

	// The tile something that never moves sits on: pellets and power pellets, which the player
	// eats by entering their tile.
	struct OnTile
	{
		TilePosition tile;
	};

	// Tags for the maze's tiles (see SpawnMaze).
	struct Wall
	{
	};

	// On the TileLayer that draws every wall (SpawnWallLayer), so the game finds its own layer and leaves any other
	// TileLayer alone.
	struct WallLayer
	{
	};

	struct Pellet
	{
	};

	struct PowerPellet
	{
	};

	struct Fruit
	{
	};

	// The enemy house's door: enemies pass through it, the player doesn't.
	struct Door
	{
	};

	// Tag: spawned by the rendering stress test, removed when it ends.
	struct StressShape
	{
	};

	struct FruitSpawnTimer
	{
		float seconds = 0.0f;
		engine::core::Random random{2024u}; // picks the tile; seeded, so a run is repeatable
	};
} // namespace game
