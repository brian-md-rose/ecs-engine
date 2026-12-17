#include "ecs/particles.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "ecs/commandbuffer.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/shape.hpp"

namespace engine::ecs
{
	namespace
	{
		std::uint8_t Mix(std::uint8_t from, std::uint8_t to, float t) noexcept
		{
			const float value = static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * t;
			return static_cast<std::uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
		}

		graphics::Color Mix(const graphics::Color& from, const graphics::Color& to, float t) noexcept
		{
			return {Mix(from.r, to.r, t), Mix(from.g, to.g, t), Mix(from.b, to.b, t), Mix(from.a, to.a, t)};
		}

		float Between(core::Random& random, float low, float high)
		{
			if (high < low) std::swap(low, high);
			return low + (high - low) * random.Unit();
		}

		void Apply(const Particle& particle, graphics::Transform& transform, graphics::Shape& shape)
		{
			const float t = std::clamp(particle.age / particle.life, 0.0f, 1.0f);
			const float radius = std::max(0.0f, particle.startRadius * (1.0f + (particle.endScale - 1.0f) * t));
			shape.radius = radius;
			shape.color = Mix(particle.startColor, particle.endColor, t);
			transform.position = {particle.centre.x - radius, particle.centre.y - radius};
		}

		Particle Spawn(const ParticleEmitter& emitter, graphics::Position at, core::Random& random)
		{
			constexpr float kDegrees = std::numbers::pi_v<float> / 180.0f;
			const float angle = (emitter.angle + (random.Unit() - 0.5f) * emitter.spread) * kDegrees;
			const float speed = Between(random, emitter.speedMin, emitter.speedMax);
			Particle particle;
			particle.centre = at;
			particle.velocity = {std::cos(angle) * speed, std::sin(angle) * speed};
			particle.gravity = {emitter.gravityX, emitter.gravityY};
			particle.startColor = emitter.startColor;
			particle.endColor = emitter.endColor;
			particle.startRadius = Between(random, emitter.sizeMin, emitter.sizeMax) * 0.5f;
			particle.endScale = emitter.endScale;
			particle.life = std::max(0.001f, Between(random, emitter.lifeMin, emitter.lifeMax));
			return particle;
		}
	} // namespace

	void Burst(Registry& registry, Entity emitter, int count)
	{
		if (count <= 0 || !registry.IsAlive(emitter)) return;
		if (ParticleEmitter* found = registry.TryGetComponent<ParticleEmitter>(emitter)) found->burst += count;
	}

	int UpdateParticles(Registry& registry, CommandBuffer& commands, double dt)
	{
		const float step = static_cast<float>(dt);
		int alive = 0;
		registry.Each<Particle, graphics::Transform, graphics::Shape>(
		    [&](Entity entity, Particle& particle, graphics::Transform& transform, graphics::Shape& shape)
		{
			particle.age += step;
			if (particle.age >= particle.life)
			{
				commands.Destroy(entity);
				return;
			}
			particle.velocity.x += particle.gravity.x * step;
			particle.velocity.y += particle.gravity.y * step;
			particle.centre.x += particle.velocity.x * step;
			particle.centre.y += particle.velocity.y * step;
			Apply(particle, transform, shape);
			++alive;
		});
		return alive;
	}

	void EmitParticles(Registry& registry, ParticleSettings& settings, double dt, int alive)
	{
		struct Spawn1
		{
			Particle particle;
			std::uint8_t layer;
		};
		std::vector<Spawn1> spawns;
		const float step = static_cast<float>(dt);
		int room = settings.maxParticles - alive;
		registry.Each<ParticleEmitter, graphics::Transform>(
		    [&](Entity, ParticleEmitter& emitter, const graphics::Transform& transform)
		{
			float owed = static_cast<float>(emitter.burst);
			emitter.burst = 0;
			if (emitter.active && emitter.rate > 0.0f)
			{
				emitter.carry += emitter.rate * step;
				const float whole = std::floor(emitter.carry);
				owed += whole;
				emitter.carry -= whole;
			}
			else
			{
				emitter.carry = 0.0f;
			}
			for (int i = 0; i < static_cast<int>(owed) && room > 0; ++i, --room)
			{
				spawns.push_back({Spawn(emitter, transform.position, settings.random), emitter.layer});
			}
		});
		for (const Spawn1& s : spawns)
		{
			const Entity entity = registry.Create();
			graphics::Transform transform;
			graphics::Shape shape{.kind = graphics::ShapeKind::Circle, .layer = s.layer};
			Apply(s.particle, transform, shape);
			registry.Add<Particle>(entity, s.particle);
			registry.Add<graphics::Transform>(entity, transform);
			registry.Add<graphics::Shape>(entity, shape);
		}
	}

	void ParticleSystem(World& world, const FrameContext& context)
	{
		if (!world.resources.Has<ParticleSettings>()) world.resources.Emplace<ParticleSettings>();
		ParticleSettings& settings = world.resources.Get<ParticleSettings>();
		const int alive = UpdateParticles(world.registry, world.commands, context.dt);
		EmitParticles(world.registry, settings, context.dt, alive);
	}
} // namespace engine::ecs
