#pragma once

#include "difficulty.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "events.hpp"

// The game's systems, in the phase each belongs to. MazeGame registers them in this order. The
// screens' own systems are in screens.hpp, and what happens when a screen starts or ends is in
// gamestates.hpp.
namespace game
{
	// The current level's tuning, from the DifficultyTable and GameFlow resources.
	[[nodiscard]] const LevelTuning& LevelTuningOf(const engine::ecs::World& world);

	// Run conditions. Everything else uses the engine's InState (ecs/states.hpp).

	// True while the round is being played: Round::Active, and not paused. The player moves,
	// eats and can be caught only then.
	[[nodiscard]] bool IsRoundLive(const engine::ecs::World& world);

	// What the screens do to the game in progress. They request the next screen through
	// NextState<Screen> and leave the rest to the enter systems.

	// Starts a game: the score back to 0, every life (Settings) and level 1. The pellets are new
	// because entering Playing creates the world (SpawnGameWorld).
	void StartNewGame(engine::ecs::World& world);

	// The last life is gone: asks for the screen after a game (ScreenAfterGame).
	void EndGame(engine::ecs::World& world);

	// The player gave up from the pause menu: the name entry if the score beats the record, else
	// the title.
	void AbandonGame(engine::ecs::World& world);

	// Puts every mover back at its Spawn, running at the level's player speed if it is the
	// player, and the enemies back in the house to wait for their release times again.
	void ResetActors(engine::ecs::World& world);

	// Respawns every pellet and power pellet.
	void ResetPellets(engine::ecs::World& world);

	// Creates the game's entities from the TileMap: the maze with its pellets, the player, the enemies
	// and the HUD, all scoped to leave when the Title is entered. Does nothing if GameWorld says they
	// already exist (coming back from a LevelTransition).
	void SpawnGameWorld(engine::ecs::World& world);

	// Input

	// Steps Controls from the keyboard. Runs first, so every later system sees this update's
	// actions.
	void ControlsSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// The stress-test toggle. Runs on every screen. (The screens' input is in screens.hpp.)
	void GameStateSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// Update

	// While Playing and not paused: counts the time in Ready and Dying and moves on when it is
	// up. Ready becomes Active; Dying becomes Ready, or ends the game once no lives are left.
	void RoundTimerSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// While the round is live: after kFruitSpawnInterval seconds, puts a fruit on a random empty tile
	// (see SpawnFruitOnFreeTile) unless one is already there, and starts counting again.
	void FruitSpawnTimerSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// Puts one fruit on a random tile that started with a pellet or power pellet (none left on it, no fruit,
	// player or enemy on it). Does nothing if a fruit is already out or no tile is free.
	void SpawnFruitOnFreeTile(engine::ecs::World& world);

	// While on the level transition: moves on to the next level when its time is up.
	void LevelTransitionSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// Only while the round is live:

	// Passes the last direction pressed to player-controlled grid movers. The player keeps
	// moving after the key is released, and a turn pressed before a junction is taken there.
	void PlayerInputSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// Moves every grid mover through the maze (StepGridMover) and places its Transform to match.
	void GridMovementSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// LateUpdate (only while the round is live)

	// Collision by shared tile: the player eats the pellet or power pellet on its tile
	// (destroyed through world.commands; publishes PelletEaten or PowerPelletEaten), a
	// frightened enemy on its tile is eaten (publishes EnemyEaten), and any other enemy there
	// catches it unless it is on its way home (publishes PlayerCaught). Runs after everything
	// has moved.
	void CollisionSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);

	// What the Lua rules (luarules.hpp) call. Which events do what is decided in assets/scripts/rules.lua.

	// How many pellets and power pellets are left. Events are delivered after the phase's commands are applied, so
	// the one just eaten is already gone.
	[[nodiscard]] int PelletsLeft(engine::ecs::World& world);

	// Flow: being caught costs a life and asks for Round::Dying; clearing the level publishes LevelCleared and asks
	// for Screen::LevelTransition. Whichever comes first in an update wins; the round must be Active.
	void LoseLife(engine::ecs::World& world);
	void ClearLevel(engine::ecs::World& world);

	// Render

	// Draws everything, dimmed behind the screens that sit on top of the game, and reports frame
	// times during the stress test.
	void RenderSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);
} // namespace game
