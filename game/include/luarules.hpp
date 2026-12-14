#pragma once

#include <filesystem>

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"

namespace game
{
	// What happens when the player eats something, is caught or clears the level is written in Lua, in
	// assets/scripts/rules.lua. C++ detects what happened (CollisionSystem publishes PelletEaten and so on) and
	// the bridge below hands each event to the script as `Events.Publish("PelletEaten", ...)`; the script answers
	// with the `Game` functions bound here. Movement, enemy AI, rendering and sound stay in C++.
	//
	// Events sent to Lua: PelletEaten, PowerPelletEaten, EnemyEaten(enemyId), PlayerCaught.
	//
	// The `Game` table:
	//   Game.PelletPoints, Game.PowerPelletPoints   the points values (scoring.hpp, also shown on the help screen)
	//   Game.AddScore(points)
	//   Game.PelletsLeft()                          pellets and power pellets still on the maze
	//   Game.ClearLevel()                           the level is won: plays the sound and goes to the transition
	//   Game.LoseLife()                             the player was caught: costs a life and starts the dying round
	//   Game.FrightenEnemies()                      starts a fright
	//   Game.NextEnemyPoints()                      points for the next enemy eaten in this fright (counts it eaten)
	//   Game.SendEnemyHome(enemyId)

	// Adds scripting to the world, binds `Game`, bridges the game's events to Lua and loads `rulesScript`. Call
	// during setup, before the other event subscriptions that should run after the rules (sounds).
	void AddLuaRules(engine::ecs::World& world, engine::ecs::Scheduler& scheduler,
	                 const std::filesystem::path& rulesScript);
} // namespace game
