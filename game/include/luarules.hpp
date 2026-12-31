#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "enemymodes.hpp"
#include "enemytuning.hpp"
#include "grid/direction.hpp"
#include "gridmovement.hpp"
#include "pickups.hpp"
#include "targeting.hpp"

namespace game
{
	// What happens when the player eats something, is caught or clears the level is written in Lua, in
	// assets/scripts/rules.lua. C++ detects what happened (CollisionSystem publishes PelletEaten and so on) and
	// the bridge below hands each event to the script as `Events.Publish("PelletEaten", ...)`; the script answers
	// with the `Game` functions bound here. Grid stepping, rendering and sound stay in C++.
	//
	// Events sent to Lua: PelletEaten, PowerPelletEaten, FruitEaten, EnemyEaten(enemyId), PlayerCaught.
	//
	// The `Game` table:
	//   Game.PelletPoints, Game.PowerPelletPoints, Game.FruitPoints
	//                                               the points values, from assets/data/pickups.json (PickupPoints);
	//                                               the first two are also shown on the help screen
	//   Game.AddScore(points)
	//   Game.PelletsLeft()                          pellets and power pellets still on the maze
	//   Game.ClearLevel()                           the level is won: plays the sound and goes to the transition
	//   Game.LoseLife()                             the player was caught: costs a life and starts the dying round
	//   Game.FrightenEnemies()                      starts a fright
	//   Game.NextEnemyPoints()                      points for the next enemy eaten in this fright (counts it eaten)
	//   Game.SendEnemyHome(enemyId)

	// The enemies' AI is Lua too, in assets/scripts/ai.lua. For each enemy that has somewhere to go, the steering
	// system calls SteerEnemy; that publishes `Events.Publish("EnemySteer", view)` and the script answers with
	// `Game.Turn(direction)`. C++ keeps the grid stepping (GridMovementSystem) and the tile map.
	//
	// `view` is a table: goal ("exit", "home", "patrol", "chase" or "wander"), kind (0 Grit, 1 Snare, 2 Clasp,
	// 3 Wisp), col, row, dir (Game.Dir.*), throughDoor, roll (a random integer from the game's seeded stream, for
	// wandering), spawn {col,row}, exit and home {col,row} when the maze has a house, player {col,row,dir} and
	// ally {col,row} (where Grit is; the enemy's own tile if none) while there is a player.
	//
	// More of the `Game` table, for the AI:
	//   Game.Dir.None/Up/Down/Left/Right            direction numbers (0 to 4)
	//   Game.Tuning                                 snareLookahead, claspReach, wispComfort, corners (a list by kind+1)
	//   Game.MazeSize()                             columns, rows
	//   Game.MazeStamp()                            a string that changes when the maze does
	//   Game.CanEnter(col, row, dir, throughDoor)   the tile that way is walkable (or the door, with throughDoor)
	//   Game.Neighbour(col, row, dir)               its column and row (the tunnel wraps), or nothing
	//   Game.Turn(dir, col, row)                    the answer to EnemySteer: the turn, and the tile aimed at (if any)

	// What an enemy knows when it picks its turn (see the view above).
	struct SteerQuery
	{
		Goal goal = Goal::Stay;
		Personality kind = Personality::Grit;
		GridMover mover;
		TilePosition spawn;
		std::optional<House> house;
		std::optional<GridMover> player;
		std::optional<TilePosition> ally;
		std::uint32_t roll = 0;
	};

	// The AI script's answer: the turn, and the tile it was heading for (nothing when it wanders).
	struct SteerResult
	{
		engine::grid::Direction turn = engine::grid::Direction::None;
		std::optional<TilePosition> target;
		int targetColumn = 0; // the target as the script gave it: may be off the maze (Clasp, Wisp)
		int targetRow = 0;
	};

	// Asks the AI script which way the enemy turns at its next tile. None when there is no script (or it fails).
	[[nodiscard]] SteerResult SteerEnemy(engine::ecs::World& world, const SteerQuery& query);

	// Adds scripting to the world, binds `Game`, bridges the game's events to Lua and loads `rulesScript` and, if
	// given, `aiScript`. Call during setup, before the other event subscriptions that should run after the rules
	// (sounds).
	void AddLuaRules(engine::ecs::World& world, engine::ecs::Scheduler& scheduler,
	                 const std::filesystem::path& rulesScript, const std::filesystem::path& aiScript = {});

	// Replaces the world's PickupPoints with points and gives the rules the new values as Game.PelletPoints,
	// Game.PowerPelletPoints and Game.FruitPoints. For the editor, whose Play re-reads pickups.json from the folder it
	// saves to. Call after AddLuaRules.
	void SetPickupPoints(engine::ecs::World& world, const PickupPoints& points);
} // namespace game
