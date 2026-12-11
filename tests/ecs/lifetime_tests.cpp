#include <catch2/catch_test_macros.hpp>

#include "ecs/lifetime.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

using namespace engine::ecs;
using engine::graphics::Transform;

TEST_CASE("A Lifetime counts fixed updates and destroys at zero", "[ecs][lifetime]")
{
	World world;
	const Entity three = world.registry.Create();
	world.registry.Add<Lifetime>(three, Lifetime{3});
	const Entity forever = world.registry.Create();
	for (int i = 0; i < 2; ++i)
	{
		UpdateLifetimes(world.registry, world.commands);
		world.commands.Apply(world.registry);
		CHECK(world.registry.IsAlive(three));
	}
	UpdateLifetimes(world.registry, world.commands);
	world.commands.Apply(world.registry);
	CHECK_FALSE(world.registry.IsAlive(three));
	CHECK(world.registry.IsAlive(forever));
}

TEST_CASE("A Lifetime of one lives one update, and zero or less is gone at once", "[ecs][lifetime]")
{
	World world;
	const Entity one = world.registry.Create();
	world.registry.Add<Lifetime>(one, Lifetime{1});
	const Entity zero = world.registry.Create();
	world.registry.Add<Lifetime>(zero, Lifetime{0});
	const Entity negative = world.registry.Create();
	world.registry.Add<Lifetime>(negative, Lifetime{-5});
	UpdateLifetimes(world.registry, world.commands);
	world.commands.Apply(world.registry);
	CHECK_FALSE(world.registry.IsAlive(one));
	CHECK_FALSE(world.registry.IsAlive(zero));
	CHECK_FALSE(world.registry.IsAlive(negative));
}

TEST_CASE("KillOutside destroys things past the area plus margin", "[ecs][lifetime]")
{
	World world;
	const KillArea area{{{0.0f, 0.0f}, {640.0f, 360.0f}}};
	const auto make = [&](float x, float y, float margin)
	{
		const Entity e = world.registry.Create();
		world.registry.Add<Transform>(e, Transform{.position = {x, y}});
		world.registry.Add<KillOutside>(e, KillOutside{margin});
		return e;
	};
	const Entity inside = make(100, 100, 0);
	const Entity edge = make(640, 360, 0); // on the edge is still inside
	const Entity inMargin = make(-10, 100, 16);
	const Entity pastMargin = make(-20, 100, 16);
	const Entity below = make(100, 400, 16);
	const Entity noTransform = world.registry.Create();
	world.registry.Add<KillOutside>(noTransform, KillOutside{});
	UpdateKillOutside(world.registry, world.commands, area);
	world.commands.Apply(world.registry);
	CHECK(world.registry.IsAlive(inside));
	CHECK(world.registry.IsAlive(edge));
	CHECK(world.registry.IsAlive(inMargin));
	CHECK_FALSE(world.registry.IsAlive(pastMargin));
	CHECK_FALSE(world.registry.IsAlive(below));
	CHECK(world.registry.IsAlive(noTransform));
}

TEST_CASE("A thing that qualifies twice is destroyed once, and the systems read the world", "[ecs][lifetime]")
{
	World world;
	const Entity e = world.registry.Create();
	world.registry.Add<Lifetime>(e, Lifetime{1});
	world.registry.Add<Transform>(e, Transform{.position = {-500.0f, 0.0f}});
	world.registry.Add<KillOutside>(e, KillOutside{});
	const FrameContext context;
	KillOutsideSystem(world, context); // no KillArea resource: nothing happens
	world.commands.Apply(world.registry);
	CHECK(world.registry.IsAlive(e));
	world.resources.Emplace<KillArea>(KillArea{{{0.0f, 0.0f}, {640.0f, 360.0f}}});
	LifetimeSystem(world, context);
	KillOutsideSystem(world, context);
	world.commands.Apply(world.registry);
	CHECK_FALSE(world.registry.IsAlive(e));
}

TEST_CASE("The kill area follows the camera", "[ecs][lifetime]")
{
	engine::graphics::Camera camera;
	camera.logicalWidth = 640;
	camera.logicalHeight = 360;
	camera.position = {100.0f, 50.0f};
	camera.zoom = 2;
	const KillArea area = KillArea::Of(camera);
	CHECK(area.bounds.topLeft.x == 100.0f);
	CHECK(area.bounds.size.x == 320.0f);
	CHECK(area.bounds.size.y == 180.0f);
}
