#include "collision/shapes.hpp"

#include <algorithm>
#include <limits>

namespace engine::collision
{
	namespace
	{
		constexpr float kInfinity = std::numeric_limits<float>::infinity();

		// When the move along one axis first meets the target on that axis, and when it has passed it.
		struct AxisTimes
		{
			float entry = -kInfinity;
			float exit = kInfinity;
			bool apart = false; // no motion on this axis and the boxes do not share it, so they can never meet
		};

		AxisTimes TimesOnAxis(float movingStart, float movingEnd, float targetStart, float targetEnd, float delta) noexcept
		{
			AxisTimes times;
			if (delta > 0.0F)
			{
				times.entry = (targetStart - movingEnd) / delta;
				times.exit = (targetEnd - movingStart) / delta;
			}
			else if (delta < 0.0F)
			{
				times.entry = (targetEnd - movingStart) / delta;
				times.exit = (targetStart - movingEnd) / delta;
			}
			else
			{
				times.apart = !(movingStart < targetEnd && targetStart < movingEnd);
			}
			return times;
		}
	} // namespace

	SweepHit Sweep(const Box& moving, float dx, float dy, const Box& target) noexcept
	{
		SweepHit none;
		if (Overlaps(moving, target)) return {true, 0.0F, 0, 0};

		const AxisTimes x = TimesOnAxis(moving.x, moving.Right(), target.x, target.Right(), dx);
		const AxisTimes y = TimesOnAxis(moving.y, moving.Bottom(), target.y, target.Bottom(), dy);
		if (x.apart || y.apart) return none;

		const float entry = std::max(x.entry, y.entry);
		const float exit = std::min(x.exit, y.exit);
		if (entry >= exit || exit < 0.0F || entry >= 1.0F) return none; // entry == exit is a single point, a graze
		if (entry < 0.0F) return none; // moving apart, not overlapping: an axis was already passed

		SweepHit hit;
		hit.hit = true;
		hit.time = entry;
		if (x.entry > y.entry)
		{
			hit.normalX = dx > 0.0F ? -1 : 1;
		}
		else
		{
			hit.normalY = dy > 0.0F ? -1 : 1;
		}
		return hit;
	}
} // namespace engine::collision
