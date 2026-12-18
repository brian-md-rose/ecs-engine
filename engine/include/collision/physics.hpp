#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <optional>
#include <vector>

#include "collision/mover.hpp"
#include "collision/tileshapes.hpp"
#include "ecs/registry.hpp"

namespace engine::ecs
{
	class Registry;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

// Physics bodies: velocity, gravity, drag and bounce for entities, with collision against the tile grid and solids
// through the pixel mover (collision/mover.hpp). See docs/physics.md.
//
//     registry.Add<collision::Velocity>(ball, {});
//     registry.Add<collision::RigidBody>(ball, collision::RigidBody{.bounce = 0.6f});
//     registry.Add<collision::Collider>(ball, collision::Collider{.kind = ColliderKind::Circle, .radius = 4});
//     world.resources.Emplace<collision::PhysicsWorld>().gravityY = 900.0f;
//     scheduler.Add(ecs::Phase::Update, collision::PhysicsSystem);
namespace engine::collision
{
	// Component: how fast an entity moves, in world units per second. Anything with a Velocity and a RigidBody is moved
	// by the PhysicsSystem; set or add to it from your own systems (jump, walk, knock-back).
	struct Velocity
	{
		float x = 0.0f;
		float y = 0.0f;
	};

	// Component: how an entity behaves under physics.
	struct RigidBody
	{
		float gravityScale = 1.0f; // times PhysicsWorld gravity; 0 floats, negative rises
		float drag = 0.0f;         // slows it by this fraction of its speed per second (2 loses 200% a second, so it stops in 0.5 s)
		float bounce = 0.0f;       // 0 stops dead against something, 1 comes back as fast as it arrived
		float maxSpeed = 0.0f;     // 0 for no limit
		bool collide = true;       // false passes through tiles and solids (a Collider is still needed to collide)
	};

	// Component, optional: which sides of the body were blocked in the last step. Filled by PhysicsSystem.
	struct BodyContacts
	{
		bool left = false;
		bool right = false;
		bool up = false;
		bool down = false; // standing on something
	};

	// Component: a rectangle of water (or mud, or anything slow). The entity's Transform position is the top-left;
	// width and height are world pixels. A body whose centre is inside it falls and moves differently: gravity is
	// times gravityScale, drag is added to the body's own, and speed is capped at maxSpeed. Registered for scenes as
	// "WaterZone". Where zones overlap, the first in scene order (ecs::SceneOrderLess: lowest StableId, else top-left) applies.
	struct WaterZone
	{
		float width = 0.0f;
		float height = 0.0f;
		float gravityScale = 0.25f; // times the body's own gravity scale; 0 floats, 1 changes nothing
		float drag = 3.0f;          // added to the body's drag, as RigidBody::drag
		float maxSpeed = 0.0f;      // 0 for no extra limit, else the speed limit while inside
	};

	// Component, optional: whether the body is in water. Filled by PhysicsSystem for a body that has it. `depth` is
	// how much of the body's collider is under the zone, 0 to 1 (1 when it has no collider and is inside).
	struct Submerged
	{
		bool inWater = false;
		float depth = 0.0f;
	};

	// Resource: what bodies fall in and collide with.
	struct PhysicsWorld
	{
		float gravityX = 0.0f; // world units per second per second; y is down, so a platformer sets gravityY
		float gravityY = 0.0f;
		const TileGrid* tiles = nullptr; // not owned; the game keeps it alive and rebuilt (BuildTileGrid)
		std::vector<Solid> solids;       // doors, platforms; the game moves them with MoveSolid
		// A body hitting something slower than this (units per second) does not bounce, so a ball settles instead of
		// jittering forever.
		float restSpeed = 24.0f;
	};

	// What FindWaterZone found.
	struct WaterHit
	{
		ecs::Entity entity = ecs::Entity::Null; // the WaterZone's entity
		WaterZone zone;                         // a copy of its settings
		float depth = 0.0f;                     // share of the box under the zone, 0 to 1
	};

	// For a body that is not a PhysicsSystem body (a plain Body stepped by your own code): the water zone whose area
	// holds the centre of `box`, first in scene order (see ecs::SceneOrderLess), with how much of the box is inside it. nullopt if none. Zones
	// are read each call, so a zone whose Transform y or height changes every frame (a room that floods) is followed.
	[[nodiscard]] std::optional<WaterHit> FindWaterZone(const ecs::Registry& registry, const PixelBox& box);

	// Moves every Velocity + RigidBody entity that has a Transform by `dt` seconds: gravity, drag, speed limit, then the
	// move, a whole pixel at a time against the tiles and solids when the entity has a Collider (a circle collides as
	// its bounding box). Bounces and BodyContacts follow from what it hit.
	void StepPhysics(ecs::Registry& registry, const PhysicsWorld& physics, double dt);

	// For a Scheduler, Phase::Update. Does nothing until the world has a PhysicsWorld resource.
	void PhysicsSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::collision
