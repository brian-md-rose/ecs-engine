#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/stableid.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

namespace
{
	using Catch::Approx;
	using namespace engine::collision;
	using engine::ecs::Entity;
	using engine::ecs::StableId;
	using engine::ecs::Registry;
	using engine::graphics::Transform;

	Entity MakeBall(Registry& registry, float x, float y, RigidBody body = {}, bool withBox = true)
	{
		const Entity e = registry.Create();
		registry.Add<Transform>(e, Transform{.position = {x, y}});
		registry.Add<Velocity>(e, Velocity{});
		registry.Add<RigidBody>(e, body);
		registry.Add<BodyContacts>(e, BodyContacts{});
		if (withBox) registry.Add<Collider>(e, Collider{ColliderKind::Box, 0, 0, 8, 8, 0, 0});
		return e;
	}

	// A 10 x 5 grid of 16 px tiles with a solid floor along the bottom row.
	TileGrid FloorGrid()
	{
		TileGrid grid(10, 5, 16);
		for (int c = 0; c < 10; ++c) grid.Set(c, 4, Shapes::Solid());
		return grid;
	}
} // namespace

TEST_CASE("A body without a world moves by velocity and gravity", "[collision][physics]")
{
	Registry registry;
	PhysicsWorld physics;
	physics.gravityY = 100.0f;
	const Entity e = MakeBall(registry, 10.0f, 10.0f, {}, false);
	registry.GetComponent<Velocity>(e).x = 30.0f;
	StepPhysics(registry, physics, 0.5);
	CHECK(registry.GetComponent<Velocity>(e).y == Approx(50.0f));
	CHECK(registry.GetComponent<Transform>(e).position.x == Approx(25.0f));
	CHECK(registry.GetComponent<Transform>(e).position.y == Approx(35.0f));
}

TEST_CASE("Drag slows a body and the speed limit caps it", "[collision][physics]")
{
	Registry registry;
	PhysicsWorld physics;
	const Entity slow = MakeBall(registry, 0, 0, RigidBody{.drag = 2.0f}, false);
	registry.GetComponent<Velocity>(slow).x = 100.0f;
	const Entity capped = MakeBall(registry, 0, 0, RigidBody{.maxSpeed = 50.0f}, false);
	registry.GetComponent<Velocity>(capped) = Velocity{300.0f, 400.0f};
	StepPhysics(registry, physics, 0.25);
	CHECK(registry.GetComponent<Velocity>(slow).x == Approx(50.0f));
	const Velocity v = registry.GetComponent<Velocity>(capped);
	CHECK(std::hypot(v.x, v.y) == Approx(50.0f));
}

TEST_CASE("A falling body lands on the floor and stays put", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	physics.tiles = &grid;
	const Entity e = MakeBall(registry, 20.0f, 0.0f);
	for (int i = 0; i < 120; ++i) StepPhysics(registry, physics, 1.0 / 60.0);
	const Transform t = registry.GetComponent<Transform>(e);
	CHECK(t.position.y == Approx(64.0f - 8.0f)); // floor top at y 64, box is 8 tall
	CHECK(registry.GetComponent<Velocity>(e).y == 0.0f);
	CHECK(registry.GetComponent<BodyContacts>(e).down);
}

TEST_CASE("A bouncy body comes back up and a dead one does not", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	physics.tiles = &grid;
	const Entity bouncy = MakeBall(registry, 20.0f, 20.0f, RigidBody{.bounce = 0.5f});
	const Entity dead = MakeBall(registry, 60.0f, 20.0f);
	bool bouncedUp = false;
	bool deadBounced = false;
	for (int i = 0; i < 90; ++i)
	{
		StepPhysics(registry, physics, 1.0 / 60.0);
		if (registry.GetComponent<Velocity>(bouncy).y < -50.0f) bouncedUp = true;
		if (registry.GetComponent<Velocity>(dead).y < 0.0f) deadBounced = true;
	}
	CHECK(bouncedUp);
	CHECK_FALSE(deadBounced);
}

TEST_CASE("A body stops at a wall and a slow speed still adds up", "[collision][physics]")
{
	Registry registry;
	TileGrid grid(10, 5, 16);
	grid.Set(5, 2, Shapes::Solid()); // wall at x 80
	PhysicsWorld physics;
	physics.tiles = &grid;
	const Entity wallHit = MakeBall(registry, 40.0f, 32.0f);
	registry.GetComponent<Velocity>(wallHit).x = 200.0f;
	const Entity crawler = MakeBall(registry, 10.0f, 0.0f);
	registry.GetComponent<Velocity>(crawler).x = 15.0f; // a quarter pixel an update
	for (int i = 0; i < 60; ++i) StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<Transform>(wallHit).position.x == Approx(72.0f)); // right edge on x 80
	CHECK(registry.GetComponent<BodyContacts>(wallHit).right);
	CHECK(registry.GetComponent<Velocity>(wallHit).x == 0.0f);
	CHECK(registry.GetComponent<Transform>(crawler).position.x == Approx(25.0f).margin(0.01));
}

TEST_CASE("A circle collides as its bounding box and collide = false ignores the world", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	physics.tiles = &grid;
	const Entity circle = registry.Create();
	registry.Add<Transform>(circle, Transform{.position = {20.0f, 0.0f}});
	registry.Add<Velocity>(circle, Velocity{});
	registry.Add<RigidBody>(circle, RigidBody{});
	registry.Add<Collider>(circle, Collider{ColliderKind::Circle, 4.0f, 4.0f, 0, 0, 4.0f, 0}); // centre offset
	const Entity ghost = MakeBall(registry, 60.0f, 0.0f, RigidBody{.collide = false});
	for (int i = 0; i < 120; ++i) StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<Transform>(circle).position.y == Approx(64.0f - 8.0f));
	CHECK(registry.GetComponent<Transform>(ghost).position.y > 100.0f);
}

TEST_CASE("A body resting on the floor reports down without gravity", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.tiles = &grid; // no gravity: a top-down style world
	const Entity e = MakeBall(registry, 20.0f, 56.0f);
	StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<BodyContacts>(e).down);
	const Entity up = MakeBall(registry, 40.0f, 30.0f);
	StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK_FALSE(registry.GetComponent<BodyContacts>(up).down);
}

TEST_CASE("Ceilings, left walls and bounces off walls", "[collision][physics]")
{
	Registry registry;
	TileGrid grid(10, 5, 16);
	grid.Set(2, 2, Shapes::Solid()); // wall at x 32..48, y 32..48
	grid.Set(6, 0, Shapes::Solid()); // ceiling block at x 96..112, y 0..16
	PhysicsWorld physics;
	physics.tiles = &grid;
	const Entity left = MakeBall(registry, 60.0f, 36.0f, RigidBody{.bounce = 1.0f});
	registry.GetComponent<Velocity>(left).x = -120.0f;
	const Entity head = MakeBall(registry, 100.0f, 30.0f);
	registry.GetComponent<Velocity>(head).y = -120.0f;
	StepPhysics(registry, physics, 0.5);
	CHECK(registry.GetComponent<Transform>(left).position.x == Approx(48.0f)); // flush against the wall's right side
	CHECK(registry.GetComponent<Velocity>(left).x == Approx(120.0f));          // bounced back at the same speed
	CHECK(registry.GetComponent<BodyContacts>(left).left);
	CHECK(registry.GetComponent<Transform>(head).position.y == Approx(16.0f)); // under the ceiling block
	CHECK(registry.GetComponent<BodyContacts>(head).up);
	CHECK(registry.GetComponent<Velocity>(head).y == 0.0f);
}

TEST_CASE("A hit slower than restSpeed does not bounce", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.tiles = &grid;
	physics.restSpeed = 50.0f;
	const Entity slow = MakeBall(registry, 20.0f, 50.0f, RigidBody{.bounce = 1.0f});
	registry.GetComponent<Velocity>(slow).y = 40.0f;
	const Entity fast = MakeBall(registry, 60.0f, 20.0f, RigidBody{.bounce = 1.0f});
	registry.GetComponent<Velocity>(fast).y = 100.0f;
	StepPhysics(registry, physics, 0.5);
	CHECK(registry.GetComponent<Velocity>(slow).y == 0.0f);
	CHECK(registry.GetComponent<Velocity>(fast).y == Approx(-100.0f));
}

TEST_CASE("Solids stop bodies, and a grid origin shifts the world", "[collision][physics]")
{
	Registry registry;
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	physics.solids.push_back(Solid{{0, 40, 100, 8}, false});
	const Entity onSolid = MakeBall(registry, 10.0f, 0.0f);
	for (int i = 0; i < 90; ++i) StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<Transform>(onSolid).position.y == Approx(32.0f));
	CHECK(registry.GetComponent<BodyContacts>(onSolid).down);

	TileGrid grid = FloorGrid();
	grid.SetOrigin(1000.0f, 500.0f); // the floor's top is at world y 564
	PhysicsWorld shifted;
	shifted.gravityY = 600.0f;
	shifted.tiles = &grid;
	const Entity inWorld = MakeBall(registry, 1020.0f, 500.0f);
	for (int i = 0; i < 120; ++i) StepPhysics(registry, shifted, 1.0 / 60.0);
	CHECK(registry.GetComponent<Transform>(inWorld).position.y == Approx(556.0f));
	CHECK(registry.GetComponent<Transform>(inWorld).position.x == Approx(1020.0f));
}

TEST_CASE("PhysicsSystem does nothing without a PhysicsWorld, and does with one", "[collision][physics]")
{
	engine::ecs::World world;
	const Entity e = MakeBall(world.registry, 0.0f, 0.0f, {}, false);
	world.registry.GetComponent<Velocity>(e).x = 60.0f;
	engine::ecs::FrameContext context;
	context.dt = 1.0;
	PhysicsSystem(world, context);
	CHECK(world.registry.GetComponent<Transform>(e).position.x == 0.0f);
	world.resources.Emplace<PhysicsWorld>();
	PhysicsSystem(world, context);
	CHECK(world.registry.GetComponent<Transform>(e).position.x == Approx(60.0f));
}

TEST_CASE("A bouncy body settles on the floor under strong gravity", "[collision][physics]")
{
	Registry registry;
	TileGrid grid = FloorGrid();
	PhysicsWorld physics;
	physics.gravityY = 2000.0f; // 33 units per second gained each update, above restSpeed
	physics.tiles = &grid;
	const Entity e = MakeBall(registry, 20.0f, 30.0f, RigidBody{.bounce = 0.5f});
	for (int i = 0; i < 300; ++i) StepPhysics(registry, physics, 1.0 / 60.0);
	for (int i = 0; i < 30; ++i)
	{
		StepPhysics(registry, physics, 1.0 / 60.0);
		CHECK(registry.GetComponent<BodyContacts>(e).down);
		CHECK(registry.GetComponent<Velocity>(e).y == 0.0f);
	}
}

TEST_CASE("A body in a water zone falls slower, is slowed and reports Submerged", "[collision][physics][water]")
{
	Registry registry;
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	const Entity water = registry.Create();
	registry.Add<Transform>(water, Transform{.position = {0, 100}});
	registry.Add<WaterZone>(
	    water, WaterZone{.width = 200, .height = 200, .gravityScale = 0.25f, .drag = 4.0f, .maxSpeed = 40.0f});

	const Entity dry = MakeBall(registry, 300.0f, 0.0f); // beside the zone, not in it
	const Entity wet = MakeBall(registry, 60.0f, 120.0f);
	registry.Add<Submerged>(wet, Submerged{});
	registry.Add<Submerged>(dry, Submerged{});
	for (int i = 0; i < 60; ++i)
		StepPhysics(registry, physics, 1.0 / 60.0);

	CHECK(registry.GetComponent<Velocity>(dry).y > 300.0f); // free fall
	const float wetSpeed = registry.GetComponent<Velocity>(wet).y;
	CHECK(wetSpeed > 0.0f);
	CHECK(wetSpeed <= 40.0f + 0.01f);
	CHECK(registry.GetComponent<Submerged>(wet).inWater);
	CHECK(registry.GetComponent<Submerged>(wet).depth == Approx(1.0f));
	CHECK_FALSE(registry.GetComponent<Submerged>(dry).inWater);
}

TEST_CASE("Submerged depth is the share of the body under the zone, and zero gravity scale floats",
          "[collision][physics][water]")
{
	Registry registry;
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	const Entity water = registry.Create();
	registry.Add<Transform>(water, Transform{.position = {0, 100}});
	registry.Add<WaterZone>(water, WaterZone{.width = 100, .height = 100, .gravityScale = 0.0f, .drag = 0.0f});
	const Entity body = MakeBall(registry, 10.0f, 96.0f); // 8 px tall, centre at y 100: just inside, half under
	registry.Add<Submerged>(body, Submerged{});
	StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<Submerged>(body).inWater);
	CHECK(registry.GetComponent<Submerged>(body).depth == Approx(0.5f));
	CHECK(registry.GetComponent<Velocity>(body).y == Approx(0.0f));
}

TEST_CASE("FindWaterZone finds the zone for a plain box and follows a rising level", "[collision][physics][water]")
{
	Registry registry;
	const Entity water = registry.Create();
	registry.Add<Transform>(water, Transform{.position = {0, 100}});
	registry.Add<WaterZone>(water, WaterZone{.width = 100, .height = 50, .drag = 5.0f});
	const PixelBox player{40, 90, 8, 16}; // centre y 98: just above the surface at 100

	CHECK_FALSE(FindWaterZone(registry, player).has_value());
	CHECK_FALSE(FindWaterZone(registry, PixelBox{300, 120, 8, 16}).has_value()); // beside the zone

	const PixelBox wading{40, 96, 8, 16}; // centre y 104, 12 of 16 pixels under the surface
	auto hit = FindWaterZone(registry, wading);
	REQUIRE(hit.has_value());
	CHECK(hit->entity == water);
	CHECK(hit->zone.drag == Approx(5.0f));
	CHECK(hit->depth == Approx(0.75f));

	// The room floods: the Transform y and the height change every frame, and the next query sees it.
	registry.GetComponent<Transform>(water).position.y = 80.0f;
	registry.GetComponent<WaterZone>(water).height = 70.0f;
	hit = FindWaterZone(registry, player);
	REQUIRE(hit.has_value());
	CHECK(hit->depth == Approx(1.0f));
	registry.GetComponent<WaterZone>(water).width = 0.0f; // a zone with no area is ignored
	CHECK_FALSE(FindWaterZone(registry, player).has_value());
}

TEST_CASE("A zone that rises under a PhysicsSystem body is followed step by step", "[collision][physics][water]")
{
	Registry registry;
	PhysicsWorld physics;
	const Entity water = registry.Create();
	registry.Add<Transform>(water, Transform{.position = {0, 200}});
	registry.Add<WaterZone>(water, WaterZone{.width = 100, .height = 100});
	const Entity body = MakeBall(registry, 20.0f, 100.0f);
	registry.Add<Submerged>(body, Submerged{});
	StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK_FALSE(registry.GetComponent<Submerged>(body).inWater);
	registry.GetComponent<Transform>(water).position.y = 90.0f; // the surface passes the body
	StepPhysics(registry, physics, 1.0 / 60.0);
	CHECK(registry.GetComponent<Submerged>(body).inWater);
}

TEST_CASE("Overlapping water zones: the first in scene order wins whatever the entity numbers",
          "[collision][physics][water][determinism]")
{
	Registry registry;
	PhysicsWorld physics;
	physics.gravityY = 600.0f;
	const Entity filler = registry.Create();
	const Entity thick = registry.Create(); // number 1, listed after `thin` once ids are reused
	registry.Destroy(filler);
	const Entity thin = registry.Create(); // reuses number 0
	REQUIRE(thin.id < thick.id);
	registry.Add<Transform>(thick, Transform{.position = {0, 100}});
	registry.Add<WaterZone>(thick, WaterZone{.width = 100, .height = 100, .drag = 1.0f});
	registry.Add<Transform>(thin, Transform{.position = {0, 120}});
	registry.Add<WaterZone>(thin, WaterZone{.width = 100, .height = 100, .drag = 9.0f});
	registry.Add<StableId>(thick, StableId{1});
	registry.Add<StableId>(thin, StableId{2});

	const auto hit = FindWaterZone(registry, PixelBox{40, 130, 8, 8}); // inside both
	REQUIRE(hit.has_value());
	CHECK(hit->entity == thick);
	CHECK(hit->zone.drag == Approx(1.0f));

	const Entity body = MakeBall(registry, 40.0f, 130.0f);
	registry.Add<Submerged>(body, Submerged{});
	StepPhysics(registry, physics, 1.0 / 60.0);
	// Default gravityScale 0.25 gives 2.5 after a step; drag 1 (thick) leaves 2.46, drag 9 (thin) would leave 2.13.
	CHECK(registry.GetComponent<Velocity>(body).y > 2.4f);
}
