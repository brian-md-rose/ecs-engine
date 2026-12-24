#include <catch2/catch_test_macros.hpp>

#include "ecs/particles.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/shape.hpp"
#include "graphics/transform.hpp"

using namespace engine::ecs;
using engine::graphics::Shape;
using engine::graphics::Transform;

namespace
{
	int CountParticles(Registry& registry)
	{
		int n = 0;
		registry.Each<Particle>([&](Entity, Particle&)
		{
			++n;
		});
		return n;
	}

	Entity MakeEmitter(World& world, ParticleEmitter emitter)
	{
		const Entity entity = world.registry.Create();
		world.registry.Add<Transform>(entity, Transform{.position = {100.0f, 50.0f}});
		world.registry.Add<ParticleEmitter>(entity, emitter);
		return entity;
	}

	void Step(World& world, double dt)
	{
		FrameContext context;
		context.dt = dt;
		ParticleSystem(world, context);
		world.commands.Apply(world.registry);
	}
} // namespace

TEST_CASE("An emitter spawns its rate over time, keeping the fraction", "[ecs][particles]")
{
	World world;
	MakeEmitter(world, ParticleEmitter{.rate = 30.0f, .lifeMin = 10.0f, .lifeMax = 10.0f});
	for (int i = 0; i < 60; ++i)
		Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) >= 29); // float rounding may leave the last one for the next update
	CHECK(CountParticles(world.registry) <= 30);
}

TEST_CASE("A burst spawns once, even when the emitter is inactive", "[ecs][particles]")
{
	World world;
	const Entity e = MakeEmitter(world, ParticleEmitter{.active = false, .lifeMin = 10.0f, .lifeMax = 10.0f});
	Burst(world.registry, e, 12);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 12);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 12);
}

TEST_CASE("Particles move, fade and die when their life is up", "[ecs][particles]")
{
	World world;
	const Entity e = MakeEmitter(world, ParticleEmitter{.active = false,
	                                                    .lifeMin = 1.0f,
	                                                    .lifeMax = 1.0f,
	                                                    .speedMin = 60.0f,
	                                                    .speedMax = 60.0f,
	                                                    .angle = 0.0f,
	                                                    .spread = 0.0f,
	                                                    .sizeMin = 4.0f,
	                                                    .sizeMax = 4.0f,
	                                                    .endScale = 0.0f,
	                                                    .startColor = {200, 0, 0, 255},
	                                                    .endColor = {200, 0, 0, 0}});
	Burst(world.registry, e, 1);
	Step(world, 0.5); // spawns at age 0
	world.registry.Each<Particle, Transform, Shape>([&](Entity, Particle& p, Transform&, Shape& s)
	{
		CHECK(p.centre.x == 100.0f);
		CHECK(s.radius == 2.0f);
		CHECK(s.color.a == 255);
	});
	Step(world, 0.5);
	world.registry.Each<Particle, Transform, Shape>([&](Entity, Particle& p, Transform& t, Shape& s)
	{
		CHECK(p.centre.x == 130.0f);
		CHECK(p.centre.y == 50.0f);
		CHECK(s.radius == 1.0f);
		CHECK(s.color.a == 128);
		CHECK(t.position.x == 129.0f);
	});
	Step(world, 0.6);
	CHECK(CountParticles(world.registry) == 0);
}

TEST_CASE("Gravity bends the path, and the particle cap holds", "[ecs][particles]")
{
	World world;
	world.resources.Emplace<ParticleSettings>().maxParticles = 5;
	const Entity e = MakeEmitter(world, ParticleEmitter{.active = false,
	                                                    .lifeMin = 10.0f,
	                                                    .lifeMax = 10.0f,
	                                                    .speedMin = 0.0f,
	                                                    .speedMax = 0.0f,
	                                                    .gravityY = 100.0f});
	Burst(world.registry, e, 50);
	Step(world, 0.0);
	CHECK(CountParticles(world.registry) == 5);
	Step(world, 1.0);
	world.registry.Each<Particle>([&](Entity, Particle& p)
	{
		CHECK(p.centre.y > 50.0f);
	});
}

TEST_CASE("The same seed gives the same sparks", "[ecs][particles]")
{
	auto run = []
	{
		World world;
		const Entity e = MakeEmitter(world, ParticleEmitter{.active = false, .lifeMin = 5.0f, .lifeMax = 5.0f});
		Burst(world.registry, e, 3);
		Step(world, 0.1);
		float sum = 0;
		world.registry.Each<Particle>([&](Entity, Particle& p)
		{
			sum += p.centre.x * 3.0f + p.centre.y;
		});
		return sum;
	};
	CHECK(run() == run());
}

TEST_CASE("Particles die with the emitter that made them", "[ecs][particles]")
{
	World world;
	const Entity e = MakeEmitter(world, ParticleEmitter{.active = false, .lifeMin = 10.0f, .lifeMax = 10.0f});
	Burst(world.registry, e, 8);
	Step(world, 1.0 / 60.0);
	REQUIRE(CountParticles(world.registry) == 8);
	world.registry.Destroy(e);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 0);
}

TEST_CASE("ownParticles = false lets particles outlive their emitter", "[ecs][particles]")
{
	World world;
	const Entity e =
	    MakeEmitter(world, ParticleEmitter{.active = false, .lifeMin = 10.0f, .lifeMax = 10.0f, .ownParticles = false});
	Burst(world.registry, e, 8);
	Step(world, 1.0 / 60.0);
	world.registry.Destroy(e);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 8);
}

TEST_CASE("BurstAt spawns at once with no emitter, and an owner's death clears them", "[ecs][particles]")
{
	World world;
	const ParticleEmitter look{.lifeMin = 10.0f, .lifeMax = 10.0f, .speedMin = 0.0f, .speedMax = 0.0f};
	CHECK(BurstAt(world, look, {30.0f, 40.0f}, 5) == 5);
	CHECK(CountParticles(world.registry) == 5);
	world.registry.Each<Particle>([&](Entity, Particle& p)
	{
		CHECK(p.centre.x == 30.0f);
		CHECK(p.centre.y == 40.0f);
	});
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 5); // no owner: stays

	const Entity room = world.registry.Create();
	CHECK(BurstAt(world, look, {0.0f, 0.0f}, 3, room) == 3);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 8);
	world.registry.Destroy(room);
	Step(world, 1.0 / 60.0);
	CHECK(CountParticles(world.registry) == 5);
}

TEST_CASE("BurstAt respects the particle cap, and ClearParticles removes everything", "[ecs][particles]")
{
	World world;
	world.resources.Emplace<ParticleSettings>().maxParticles = 4;
	const ParticleEmitter look{.lifeMin = 10.0f, .lifeMax = 10.0f};
	CHECK(BurstAt(world, look, {0.0f, 0.0f}, 10) == 4);
	CHECK(BurstAt(world, look, {0.0f, 0.0f}, 10) == 0);
	CHECK(ClearParticles(world.registry) == 4);
	CHECK(CountParticles(world.registry) == 0);
}

TEST_CASE("Particles take the emitter's blend mode", "[ecs][particles]")
{
	World world;
	MakeEmitter(world, ParticleEmitter{.rate = 60.0f,
	                                   .lifeMin = 10.0f,
	                                   .lifeMax = 10.0f,
	                                   .blend = engine::graphics::BlendMode::Additive});
	Step(world, 0.5);
	int additive = 0;
	world.registry.Each<Particle, engine::graphics::Shape>([&](Entity, Particle&, engine::graphics::Shape& shape)
	{
		if (shape.blend == engine::graphics::BlendMode::Additive) ++additive;
	});
	CHECK(additive == CountParticles(world.registry));
	CHECK(additive > 0);
}
