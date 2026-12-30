#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstdint>

// Collision shapes and the tests between them: boxes and circles, layer masks, and a swept box test. Pure maths:
// no SDL, no ECS, so it is tested on its own and used by any game. See docs/collision.md.
//
// Touching edges never count as overlap, for any pair of shapes.
namespace engine::collision
{
	// One bit per collision layer. A query names the layers it wants with a mask.
	using LayerMask = std::uint32_t;

	inline constexpr LayerMask kAllLayers = 0xFFFFFFFFu;

	// The mask with only layer `index` (0 to 31) set. An index outside that range gives an empty mask.
	[[nodiscard]] constexpr LayerMask Layer(unsigned index) noexcept
	{
		return index < 32u ? (LayerMask{1} << index) : LayerMask{0};
	}

	// An axis-aligned box: top-left corner and size, in the same units as Transform::position (y down).
	struct Box
	{
		float x = 0;
		float y = 0;
		float w = 0;
		float h = 0;

		[[nodiscard]] constexpr float Right() const noexcept { return x + w; }
		[[nodiscard]] constexpr float Bottom() const noexcept { return y + h; }
		[[nodiscard]] constexpr Box Moved(float dx, float dy) const noexcept { return {x + dx, y + dy, w, h}; }
		friend constexpr bool operator==(const Box&, const Box&) = default;
	};

	// A circle by its centre and radius.
	struct Circle
	{
		float x = 0;
		float y = 0;
		float radius = 0;
		friend constexpr bool operator==(const Circle&, const Circle&) = default;
	};

	[[nodiscard]] constexpr bool Overlaps(const Box& a, const Box& b) noexcept
	{
		return a.x < b.Right() && b.x < a.Right() && a.y < b.Bottom() && b.y < a.Bottom();
	}

	[[nodiscard]] constexpr bool Overlaps(const Circle& a, const Circle& b) noexcept
	{
		const float dx = a.x - b.x;
		const float dy = a.y - b.y;
		const float reach = a.radius + b.radius;
		return dx * dx + dy * dy < reach * reach;
	}

	[[nodiscard]] constexpr bool Overlaps(const Box& box, const Circle& circle) noexcept
	{
		// The point of the box nearest the centre; the circle overlaps if it is closer than the radius.
		const float nearestX = circle.x < box.x ? box.x : (circle.x > box.Right() ? box.Right() : circle.x);
		const float nearestY = circle.y < box.y ? box.y : (circle.y > box.Bottom() ? box.Bottom() : circle.y);
		const float dx = circle.x - nearestX;
		const float dy = circle.y - nearestY;
		return dx * dx + dy * dy < circle.radius * circle.radius;
	}

	[[nodiscard]] constexpr bool Overlaps(const Circle& circle, const Box& box) noexcept
	{
		return Overlaps(box, circle);
	}

	// The smallest box holding a circle.
	[[nodiscard]] constexpr Box BoundsOf(const Circle& circle) noexcept
	{
		return {circle.x - circle.radius, circle.y - circle.radius, circle.radius * 2.0F, circle.radius * 2.0F};
	}

	// Either kind of shape, so one list can hold both.
	struct Shape
	{
		enum class Kind : std::uint8_t
		{
			Box,
			Circle
		};

		Kind kind = Kind::Circle;
		Box box;       // used when kind is Box
		Circle circle; // used when kind is Circle

		[[nodiscard]] static constexpr Shape OfBox(const Box& value) noexcept { return {Kind::Box, value, {}}; }
		[[nodiscard]] static constexpr Shape OfCircle(const Circle& value) noexcept
		{
			return {Kind::Circle, {}, value};
		}
	};

	[[nodiscard]] constexpr Box BoundsOf(const Shape& shape) noexcept
	{
		return shape.kind == Shape::Kind::Box ? shape.box : BoundsOf(shape.circle);
	}

	[[nodiscard]] constexpr bool Overlaps(const Shape& a, const Shape& b) noexcept
	{
		if (a.kind == Shape::Kind::Box)
		{
			return b.kind == Shape::Kind::Box ? Overlaps(a.box, b.box) : Overlaps(a.box, b.circle);
		}
		return b.kind == Shape::Kind::Box ? Overlaps(a.circle, b.box) : Overlaps(a.circle, b.circle);
	}

	// The result of a swept test: whether the moving box meets the target, how far along the move (0 to 1), and the
	// side of the target it meets (the normal points out of the target, so a box landing on a floor has normalY -1,
	// y being down). A box already overlapping the target hits at time 0 with a zero normal.
	struct SweepHit
	{
		bool hit = false;
		float time = 1.0F;
		int normalX = 0;
		int normalY = 0;
	};

	// Moves `moving` by (dx, dy) and reports the first contact with `target`. Boxes that only touch and move apart
	// or along each other do not hit; a box resting on a floor and moving into it hits at time 0. Fast things cannot
	// tunnel because the whole path is tested, not the end point.
	[[nodiscard]] SweepHit Sweep(const Box& moving, float dx, float dy, const Box& target) noexcept;

	// The result of a segment test: whether it passes through the box's inside, and how far along it (0 to 1) it
	// first does. A segment that starts inside hits at time 0.
	struct SegmentHit
	{
		bool hit = false;
		float time = 1.0F;
	};

	// Tests the segment from (x0, y0) to (x1, y1) against `box`. It hits only if some part of it lies strictly inside
	// the box: a segment that only touches an edge or a corner, or runs along an edge, does not (the same rule as
	// Overlaps). A segment lying wholly inside hits at time 0; a zero-length one hits if its point is inside.
	[[nodiscard]] SegmentHit SegmentVsBox(float x0, float y0, float x1, float y1, const Box& box) noexcept;
} // namespace engine::collision
