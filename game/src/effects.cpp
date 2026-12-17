#include "effects.hpp"

#include "components.hpp"
#include "ecs/lifetime.hpp"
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

		constexpr int kSparkLifeUpdates = 40; // an emitter that has fired its burst is gone well before this

		// A one-off burst at the middle of the tile whose top-left is topLeft. The emitter is a throwaway entity:
		// it never emits steadily (active is false), fires `count` particles on the next update, and Lifetime
		// removes it.
		void SparkBurst(World& world, Position topLeft, int count, Color start, Color end, float speedMax)
		{
			auto& registry = world.registry;
			const Entity emitter = registry.Create();
			registry.Add<Transform>(emitter,
			                        Transform{.position = {topLeft.x + kTileSize / 2, topLeft.y + kTileSize / 2}});
			registry.Add<engine::ecs::ParticleEmitter>(
			    emitter, engine::ecs::ParticleEmitter{.active = false,
			                                          .lifeMin = 0.2f,
			                                          .lifeMax = 0.45f,
			                                          .speedMin = 8.0f,
			                                          .speedMax = speedMax,
			                                          .sizeMin = 1.0f,
			                                          .sizeMax = 2.0f,
			                                          .startColor = start,
			                                          .endColor = end,
			                                          .layer = static_cast<std::uint8_t>(kHudLayer - 1)});
			registry.Add<engine::ecs::Lifetime>(emitter, engine::ecs::Lifetime{.updates = kSparkLifeUpdates});
			engine::ecs::Burst(registry, emitter, count);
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
