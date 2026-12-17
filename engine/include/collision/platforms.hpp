#pragma once
#include <cstddef>
#include <span>
#include <vector>

#include "collision/mover.hpp"
#include "collision/physics.hpp"
#include "ecs/registry.hpp"

// Moving platforms that carry entities, and crates a body can push, for games that use PhysicsWorld.
//
//     registry.Add<collision::PlatformRider>(player);   // a body you move yourself, carried by platforms
//     registry.Add<collision::Pushable>(crate);        // a crate; give it a RigidBody for gravity
//     const auto crushed = collision::MovePlatform(registry, physics, 0, 1, 0);  // solid 0 one pixel right
//     const auto hit = collision::PushMove(registry, physics, player, 2.0f);     // walk right, shoving crates
//
// A body here is an entity with a Transform and a Collider. A crate is Pushable; a platform rider is anything with a
// RigidBody (which PhysicsSystem moves) or a PlatformRider tag (which you move yourself).
namespace engine::collision
{
	// Component (tag): a body the game moves itself that MovePlatform carries and pushes. Entities with a RigidBody or Pushable
	// Component (tag): a body the game moves itself that MovePlatform carries and pushes. Entities with a RigidBody or
	// a Pushable tag are carried without it. Registered for scenes as "PlatformRider".
	{
	};

	// Component (tag): a crate. PushMove shoves it ahead of the pusher, and a chain of crates moves together.
	// Registered for scenes as "Pushable".
	struct Pushable
	{
	};

	// Moves physics.solids[solidIndex] by whole pixels (x then y, as MoveSolid): bodies standing on it are carried, and
	// bodies in its way are pushed along. Returns the entities that were crushed (could not be moved out of the way);
	// the solid moves anyway. Nothing happens for an index out of range. Positions of moved bodies are written back
	// to their Transform.
	std::vector<ecs::Entity> MovePlatform(ecs::Registry& registry, PhysicsWorld& physics, std::size_t solidIndex,
	                                      int dx, int dy);

	// Moves `pusher` (Transform and Collider) horizontally by `dx` world units against the tiles and solids, shoving
	// any Pushable crates in the way ahead of it, up to `maxChain` crates in a row. A crate that cannot move (a wall,
	// or too many in a row) stops the pusher. Returns the sides that were blocked. The fraction of a pixel left over
	// is kept in the pusher's Transform (so it moves slowly at a low speed, as bodies do). Does not apply gravity: a
	// pushed crate falls on the next PhysicsSystem step if it has a RigidBody.
	Contacts PushMove(ecs::Registry& registry, const PhysicsWorld& physics, ecs::Entity pusher, float dx,
	                  int maxChain = 3);

	// The same push for a plain Body pusher (no Transform or Collider), against `crates` as plain Bodies, moved in
	// place, and `scene` for the tiles and solids. For code that keeps its own Body values.
	Contacts PushMove(Body& pusher, float dx, std::span<Body> crates, const Scene& scene, int maxChain = 3);

	struct BodySolidOptions
	{
		bool pushables = true;     // entities with Pushable
		bool riders = false;       // entities with PlatformRider
		bool rigidBodies = false;  // entities with RigidBody
	};

	// Appends the box of each matching entity (Transform + Collider) to `solids` as a plain, not one-way, Solid, so a
	// game that steps its own Bodies against a `Scene` collides with crates and bodies made as entities. `grid` gives the
	// origin the boxes are placed relative to (nullptr for none), as the one in Scene. Returns how many were added.
	// Remove them again (erase from the old size) before the next frame's append.
	std::size_t AppendBodySolids(const ecs::Registry& registry, std::vector<Solid>& solids,
	                             const TileGrid* grid = nullptr, const BodySolidOptions& options = {});
} // namespace engine::collision
