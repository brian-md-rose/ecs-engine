#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "ecs/registry.hpp"
#include "graphics/transform.hpp"

namespace
{
	using Catch::Approx;
	using namespace engine::collision;
	using engine::ecs::Entity;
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
