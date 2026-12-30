#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <span>
#include <vector>

#include "collision/tileshapes.hpp"

// Kinematic movement for side-on games: move a box through tiles and solids one whole pixel at a time, so nothing can
// tunnel, and carry or push bodies with moving platforms. No gravity or friction here: a game adds those in its own
// systems and passes the resulting step in. See docs/collision.md.
namespace engine::collision
{
	// A box that moves: its pixel box, plus the fraction of a pixel not yet moved on each axis (kept so a slow speed
	// still adds up to whole pixels over several updates).
	struct Body
	{
		PixelBox box{};
		float remainderX = 0.0F;
		float remainderY = 0.0F;
	};

	// A box other bodies collide with, such as a moving platform or a door. A one-way solid is stood on from above and
	// passed through otherwise, like a top-only tile.
	struct Solid
	{
		PixelBox box{};
		bool oneWay = false;
	};

	// What a mover collides with. `ignore` is a solid to skip (a platform moving the body itself), or null.
	struct Scene
	{
		const TileGrid* grid = nullptr;
		std::span<const Solid> solids{};
		const Solid* ignore = nullptr;
	};

	struct MoveOptions
	{
		bool dropThrough = false; // fall through one-way tiles and solids this update
		int stepUp = 0;           // on a horizontal move, climb up to this many pixels (slopes and low steps)
		int snapDown = 0;         // after a horizontal move from the ground, follow the ground down this many pixels
		int cornerSlip = 0;       // moving up with the head blocked: slide sideways up to this many pixels past a corner
		int cornerSlipFirst = 1;  // which side cornerSlip tries first: -1 for left, anything else for right
	};

	// Which sides of the body were blocked during a move. `down` is also true after a move that left it resting.
	struct Contacts
	{
		bool left = false;
		bool right = false;
		bool up = false;
		bool down = false;
		friend constexpr bool operator==(const Contacts&, const Contacts&) = default;
	};

	// Whether `box` is inside a wall, a solid tile or slope, or a non-one-way solid. One-way things do not count.
	[[nodiscard]] bool Blocked(const PixelBox& box, const Scene& scene) noexcept;

	// Whether the body is standing on something: ground, a top-only tile or a one-way solid directly under it.
	[[nodiscard]] bool BlockedBelow(const Body& body, const Scene& scene, bool dropThrough = false) noexcept;

	// Whether the body stands exactly on top of the solid and overlaps it sideways: it is carried when the solid moves.
	[[nodiscard]] bool RidesOn(const Body& body, const Solid& solid) noexcept;

	// Moves by `amount` pixels (fractions are kept in the body's remainder) along one axis, a pixel at a time, and
	// stops at the first thing in the way. Returns the sides that were blocked.
	Contacts MoveX(Body& body, float amount, const Scene& scene, const MoveOptions& options = {}) noexcept;
	Contacts MoveY(Body& body, float amount, const Scene& scene, const MoveOptions& options = {}) noexcept;

	// Moves a solid by whole pixels, x then y. Bodies standing on it are carried, and bodies in its way are pushed
	// along (if they cannot move, they are crushed). `scene.solids` may include `solid` itself, but then it must be the same object (it is skipped by address). Indexes into `bodies`
	// of crushed bodies are added to `crushed`; the solid is moved in any case.
	void MoveSolid(Solid& solid, int dx, int dy, std::span<Body> bodies, const Scene& scene,
	               std::vector<std::size_t>& crushed);
} // namespace engine::collision
