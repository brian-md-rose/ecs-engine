#pragma once
#include <cstddef>
#include <cstdint>

#include "core/random.hpp"
#include "ecs/entity.hpp"
#include "graphics/blend.hpp"
#include "graphics/color.hpp"
#include "graphics/transform.hpp"

namespace engine::ecs
{
	class Registry;
	class CommandBuffer;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

// Particles: short-lived dots for sparks, dust, smoke and explosions. A ParticleEmitter sits on an entity with a
// Transform and spawns particles there; each particle is an ordinary entity (a Transform, a circle Shape and a
// Particle) that moves, fades and destroys itself, so it is drawn by the normal renderer and costs nothing to a
// game that never uses it.
//
//     registry.Add<graphics::Transform>(torch, graphics::Transform{.position = {120, 80}});
//     registry.Add<ecs::ParticleEmitter>(torch, ecs::ParticleEmitter{.rate = 30, .angle = -90, .spread = 40,
//                                        .startColor = {255, 200, 60, 255}, .endColor = {255, 60, 0, 0}});
//     scheduler.Add(ecs::Phase::Update, ecs::ParticleSystem);
//
//     ecs::Burst(registry, torch, 20);   // twenty at once: a hit spark
//
// The emitter's position is where particles appear (the centre of each one). Time is fixed updates, so particles
// follow the time scale like everything else. Random numbers come from the ParticleSettings resource, so a game
// that seeds it gets the same sparks every run.
namespace engine::ecs
{
	// Component, can be saved in a scene. Angles are degrees, 0 pointing right and turning clockwise on screen, like
	// Transform::rotation, so -90 is up.
	struct ParticleEmitter
	{
		bool active = true;   // false: no steady stream (bursts still go off)
		float rate = 20.0f;   // particles per second while active
		float lifeMin = 0.4f; // seconds a particle lives, picked between the two
		float lifeMax = 0.8f;
		float speedMin = 20.0f; // world units per second
		float speedMax = 60.0f;
		float angle = -90.0f;  // the middle of the cone particles fly in
		float spread = 360.0f; // width of the cone: 360 goes every way, 0 is a straight line
		float sizeMin = 2.0f;  // diameter at birth
		float sizeMax = 4.0f;
		float endScale = 0.0f; // size at the end of life as a multiple of the size at birth
		graphics::Color startColor{255, 200, 60, 255};
		graphics::Color endColor{255, 60, 0, 0};
		float gravityX = 0.0f; // world units per second per second
		float gravityY = 0.0f;
		std::uint8_t layer = 0;   // Shape layer the particles draw on
		graphics::BlendMode blend = graphics::BlendMode::Alpha; // Additive makes the particles glow
		int burst = 0;            // particles to spawn on the next update, then back to 0; see Burst
		bool ownParticles = true; // particles die with the emitter (a room unloading takes its sparks along); false
		                          // lets them finish their life after the emitter is gone

		float carry = 0.0f; // runtime: the part of a particle not yet due
	};

	// Component on each particle entity. Runtime state, not saved in scenes.
	struct Particle
	{
		graphics::Position centre{};
		graphics::Position velocity{};
		graphics::Position gravity{};
		graphics::Color startColor{};
		graphics::Color endColor{};
		float startRadius = 1.0f;
		float endScale = 0.0f;
		float age = 0.0f;            // seconds
		float life = 1.0f;           // seconds; destroyed when age reaches it
		Entity owner = Entity::Null; // destroyed with the first update after this entity is gone; null for no owner
	};

	// Resource: shared particle settings. UpdateParticles and ParticleSystem create one with these defaults if the
	// world has none.
	struct ParticleSettings
	{
		int maxParticles = 4000; // no emitter spawns while this many particles are alive
		core::Random random{0x5041'5254ULL};
	};

	// Asks an emitter for `count` particles on the next update, on top of its steady stream. Does nothing for an
	// entity without a ParticleEmitter.
	void Burst(Registry& registry, Entity emitter, int count);

	// Fire and forget: spawns `count` particles shaped by `look` at `at` (the centre of each), with no emitter entity
	// to clean up. `look`'s rate, active and burst are ignored. If `owner` is not null the particles are destroyed once
	// it is gone, so pass an entity of the room (anything DespawnMap removes) and a room change clears them. Returns
	// how many were spawned, fewer than count when ParticleSettings::maxParticles is reached. Call between updates,
	// outside Each.
	int BurstAt(World& world, const ParticleEmitter& look, graphics::Position at, int count,
	            Entity owner = Entity::Null);

	// Destroys every particle at once (a scene change, a restart). Returns how many.
	std::size_t ClearParticles(Registry& registry);

	// Moves every Particle by dt seconds, fades it and destroys those that are out of time. Returns how many are
	// still alive.
	int UpdateParticles(Registry& registry, CommandBuffer& commands, double dt);

	// Spawns what each ParticleEmitter with a Transform owes after dt seconds (its rate, plus any burst), as long as
	// fewer than settings.maxParticles are alive after `alive` and the ones this call adds.
	void EmitParticles(Registry& registry, ParticleSettings& settings, double dt, int alive);

	// For a Scheduler, Phase::Update: UpdateParticles, then EmitParticles.
	void ParticleSystem(World& world, const FrameContext& context);
} // namespace engine::ecs
