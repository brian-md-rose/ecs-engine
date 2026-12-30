#include "collision/mover.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace engine::collision
{
	namespace
	{
		// Whole pixels to move and the fraction left, from the remainder plus `amount`. NaN and infinities move nothing.
		int TakeWhole(float& remainder, float amount) noexcept
		{
			if (!std::isfinite(amount)) return 0;
			const float total = std::clamp(remainder + amount, -100000.0F, 100000.0F);
			const float whole = std::trunc(total);
			remainder = total - whole;
			return static_cast<int>(whole);
		}

		bool HorizontalOverlap(const PixelBox& a, const PixelBox& b) noexcept
		{
			return a.x < b.Right() && b.x < a.Right();
		}

		bool SolidBlocks(const Solid& solid, const Scene& scene, const PixelBox& box) noexcept
		{
			return &solid != scene.ignore && !solid.oneWay && Overlaps(box, solid.box);
		}

		// A one-way thing the box would land on by moving from `from` to `to` (one pixel down): it was above or on the
		// surface and is now below it.
		bool LandsOnOneWay(const PixelBox& from, const Scene& scene) noexcept
		{
			for (const Solid& solid : scene.solids)
			{
				if (&solid == scene.ignore || !solid.oneWay) continue;
				if (HorizontalOverlap(from, solid.box) && from.Bottom() == solid.box.y && from.h > 0 && solid.box.h > 0)
				{
					return true;
				}
			}
			return scene.grid != nullptr && scene.grid->TopOnlyUnder(from);
		}

		bool StepDownBlocked(const PixelBox& from, const Scene& scene, bool dropThrough) noexcept
		{
			if (Blocked(from.Moved(0, 1), scene)) return true;
			return !dropThrough && LandsOnOneWay(from, scene);
		}

		// A body rising with its head blocked: the fewest pixels sideways (the preferred side first, then the other)
		// that leave it free and let it rise one more pixel. The body moves a pixel at a time like everywhere else, so
		// a side is closed once a pixel of the way is blocked and it never hops over a thin wall. Moves the body
		// sideways and returns true if there is a way.
		bool SlipPastCorner(Body& body, const Scene& scene, const MoveOptions& options) noexcept
		{
			const int first = options.cornerSlipFirst < 0 ? -1 : 1;
			std::array<bool, 2> open{{true, true}}; // [0] the preferred side, [1] the other
			for (int shift = 1; shift <= options.cornerSlip && (open[0] || open[1]); ++shift)
			{
				for (std::size_t index = 0; index < 2; ++index)
				{
					if (!open[index]) continue;
					const PixelBox beside = body.box.Moved((index == 0 ? first : -first) * shift, 0);
					if (Blocked(beside, scene))
					{
						open[index] = false;
						continue;
					}
					if (!Blocked(beside.Moved(0, -1), scene))
					{
						body.box = beside;
						return true;
					}
				}
			}
			return false;
		}
	} // namespace

	bool Blocked(const PixelBox& box, const Scene& scene) noexcept
	{
		if (scene.grid != nullptr && scene.grid->Overlaps(box)) return true;
		for (const Solid& solid : scene.solids)
		{
			if (SolidBlocks(solid, scene, box)) return true;
		}
		return false;
	}

	bool BlockedBelow(const Body& body, const Scene& scene, bool dropThrough) noexcept
	{
		return StepDownBlocked(body.box, scene, dropThrough);
	}

	bool RidesOn(const Body& body, const Solid& solid) noexcept
	{
		return body.box.Bottom() == solid.box.y && HorizontalOverlap(body.box, solid.box) && body.box.w > 0 &&
		       solid.box.w > 0;
	}

	Contacts MoveX(Body& body, float amount, const Scene& scene, const MoveOptions& options) noexcept
	{
		Contacts contacts;
		const bool wasGrounded = options.snapDown > 0 && BlockedBelow(body, scene, options.dropThrough);
		int steps = TakeWhole(body.remainderX, amount);
		const int direction = steps < 0 ? -1 : 1;
		if (steps < 0) steps = -steps;
		for (; steps > 0; --steps)
		{
			PixelBox next = body.box.Moved(direction, 0);
			if (Blocked(next, scene))
			{
				bool climbed = false;
				for (int lift = 1; lift <= options.stepUp && !climbed; ++lift)
				{
					const PixelBox raised = next.Moved(0, -lift);
					// Climb only if the way up is clear and the new spot is free.
					if (!Blocked(body.box.Moved(0, -lift), scene) && !Blocked(raised, scene))
					{
						next = raised;
						climbed = true;
					}
				}
				if (!climbed)
				{
					(direction < 0 ? contacts.left : contacts.right) = true;
					body.remainderX = 0.0F;
					break;
				}
			}
			body.box = next;
			if (wasGrounded)
			{
				// Follow ground that falls away, such as a downhill slope.
				for (int drop = 0; drop < options.snapDown && !StepDownBlocked(body.box, scene, options.dropThrough);
				     ++drop)
				{
					body.box.y += 1;
				}
			}
		}
		contacts.down = BlockedBelow(body, scene, options.dropThrough);
		return contacts;
	}

	Contacts MoveY(Body& body, float amount, const Scene& scene, const MoveOptions& options) noexcept
	{
		Contacts contacts;
		int steps = TakeWhole(body.remainderY, amount);
		const int direction = steps < 0 ? -1 : 1;
		if (steps < 0) steps = -steps;
		for (; steps > 0; --steps)
		{
			const bool blocked = direction < 0 ? Blocked(body.box.Moved(0, -1), scene)
			                                   : StepDownBlocked(body.box, scene, options.dropThrough);
			if (blocked && direction < 0 && options.cornerSlip > 0 && SlipPastCorner(body, scene, options))
			{
				body.box.y -= 1;
				continue;
			}
			if (blocked)
			{
				(direction < 0 ? contacts.up : contacts.down) = true;
				body.remainderY = 0.0F;
				break;
			}
			body.box.y += direction;
		}
		if (!contacts.down) contacts.down = BlockedBelow(body, scene, options.dropThrough);
		return contacts;
	}

	void MoveSolid(Solid& solid, int dx, int dy, std::span<Body> bodies, const Scene& scene,
	               std::vector<std::size_t>& crushed)
	{
		Scene inner = scene;
		inner.ignore = &solid;
		const auto crush = [&](std::size_t index)
		{
			for (const std::size_t seen : crushed)
			{
				if (seen == index) return;
			}
			crushed.push_back(index);
		};

		for (int axis = 0; axis < 2; ++axis)
		{
			const int delta = axis == 0 ? dx : dy;
			if (delta == 0) continue;
			// Riders (decided before the solid moves) go first, so no scratch list is needed.
			for (Body& body : bodies)
			{
				if (!RidesOn(body, solid)) continue;
				if (axis == 0) MoveX(body, static_cast<float>(delta), inner);
				else MoveY(body, static_cast<float>(delta), inner);
			}
			if (axis == 0) solid.box.x += delta;
			else solid.box.y += delta;
			for (std::size_t i = 0; i < bodies.size(); ++i)
			{
				Body& body = bodies[i];
				if (solid.oneWay || !Overlaps(body.box, solid.box)) continue;
				// In the way: shove the body out the far side along the move.
				int push = 0;
				if (axis == 0) push = delta > 0 ? solid.box.Right() - body.box.x : solid.box.x - body.box.Right();
				else push = delta > 0 ? solid.box.Bottom() - body.box.y : solid.box.y - body.box.Bottom();
				if (axis == 0) MoveX(body, static_cast<float>(push), inner);
				else MoveY(body, static_cast<float>(push), inner);
				if (Overlaps(body.box, solid.box)) crush(i);
			}
		}
	}
} // namespace engine::collision
