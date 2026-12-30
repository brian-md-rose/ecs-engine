#include "effects.hpp"

#include "components.hpp"
#include "ecs/particles.hpp"
#include "graphics/renderer2d.hpp"
#include "graphics/transform.hpp"
#include "hud.hpp"
#include "maze.hpp"

namespace game
{
	namespace
	{
		using engine::ecs::Entity;
		using engine::ecs::World;
		using engine::graphics::Color;
		using engine::graphics::Position;
		using engine::graphics::Transform;

		// A one-off burst at the middle of the tile whose top-left is topLeft. BurstAt needs no emitter entity, so
		// there is nothing to clean up afterwards.
		void SparkBurst(World& world, Position topLeft, int count, Color start, Color end, float speedMax)
		{
			const engine::ecs::ParticleEmitter look{.lifeMin = 0.2f,
			                                        .lifeMax = 0.45f,
			                                        .speedMin = 8.0f,
			                                        .speedMax = speedMax,
			                                        .sizeMin = 1.0f,
			                                        .sizeMax = 2.0f,
			                                        .startColor = start,
			                                        .endColor = end,
			                                        .layer = static_cast<std::uint8_t>(kHudLayer - 1)};
			engine::ecs::BurstAt(world, look, {topLeft.x + kTileSize / 2, topLeft.y + kTileSize / 2}, count);
		}

		// Where the player is, if there is one (tests and menus have none).
		bool PlayerTopLeft(World& world, Position& out)
		{
			bool found = false;
			world.registry.Each<PlayerControlled, Transform>([&](Entity, const PlayerControlled&, const Transform& t)
			{
				out = t.position;
				found = true;
			});
			return found;
		}

		void Shake(World& world, float amount)
		{
			if (auto* shake = world.resources.TryGet<ScreenShake>()) shake->shake.Add(amount);
		}
	} // namespace

	void OnPelletEatenEffects(World& world, const PelletEaten&)
	{
		Position at{};
		if (PlayerTopLeft(world, at))
			SparkBurst(world, at, kPelletSparks, {255, 230, 160, 255}, {255, 200, 80, 0}, 24.0f);
	}

	void OnFruitEatenEffects(World& world, const FruitEaten&)
	{
		Position at{};
		if (PlayerTopLeft(world, at))
			SparkBurst(world, at, kPelletSparks * 2, {255, 90, 90, 255}, {255, 200, 80, 0}, 32.0f);
	}

	void OnPowerPelletEatenEffects(World& world, const PowerPelletEaten&)
	{
		Position at{};
		if (PlayerTopLeft(world, at))
			SparkBurst(world, at, kPowerPelletSparks, {255, 255, 255, 255}, {120, 180, 255, 0}, 48.0f);
	}

	void OnEnemyEatenEffects(World& world, const EnemyEaten& event)
	{
		Shake(world, kEnemyEatenShake);
		const auto* transform = world.registry.TryGetComponent<Transform>(event.enemy);
		if (transform != nullptr)
			SparkBurst(world, transform->position, kEnemyEatenSparks, {160, 220, 255, 255}, {60, 90, 255, 0}, 56.0f);
	}

	void OnPlayerCaughtEffects(World& world, const PlayerCaught&)
	{
		Shake(world, kCaughtShake);
		Position at{};
		if (PlayerTopLeft(world, at))
			SparkBurst(world, at, kCaughtSparks, {255, 240, 80, 255}, {255, 60, 20, 0}, 64.0f);
	}

	void EffectsSystem(World& world, const engine::ecs::FrameContext& context)
	{
		auto& shake = world.resources.Get<ScreenShake>().shake;
		shake.Update(context.dt);
		shake.Apply(world.resources.Get<engine::graphics::Renderer2D>().camera);
	}
} // namespace game
