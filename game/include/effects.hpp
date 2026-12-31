#pragma once

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "events.hpp"
#include "graphics/camerashake.hpp"

// The game's feel: a screen shake when the player is caught or eats an enemy, and sparks when a pellet,
// power pellet or enemy is eaten. Both are engine features (CameraShake, ParticleEmitter); this file only
// says when to use them. MazeGame subscribes the handlers, and EffectsSystem decays the shake.
namespace game
{
	// Shake added by each event, 0 to 1 (see CameraShake::Add).
	inline constexpr float kCaughtShake = 0.7f;
	inline constexpr float kEnemyEatenShake = 0.3f;

	// Particles per burst.
	inline constexpr int kPelletSparks = 4;
	inline constexpr int kPowerPelletSparks = 14;
	inline constexpr int kEnemyEatenSparks = 20;
	inline constexpr int kCaughtSparks = 24;

	// Resource: the shake that moves the camera's offset.
	struct ScreenShake
	{
		engine::graphics::CameraShake shake;
	};

	// Event handlers.
	void OnPelletEatenEffects(engine::ecs::World& world, const PelletEaten& event);
	void OnPowerPelletEatenEffects(engine::ecs::World& world, const PowerPelletEaten& event);
	void OnFruitEatenEffects(engine::ecs::World& world, const FruitEaten& event);
	void OnEnemyEatenEffects(engine::ecs::World& world, const EnemyEaten& event);
	void OnPlayerCaughtEffects(engine::ecs::World& world, const PlayerCaught& event);

	// Decays the shake and puts it on the Renderer2D camera. Runs while the game is not paused.
	void EffectsSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);
} // namespace game
