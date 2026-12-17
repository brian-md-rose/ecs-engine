#include "graphics/camerafollow.hpp"

#include <algorithm>
#include <cmath>

namespace engine::graphics
{
	namespace
	{
		// One axis: the view start that centres `centre` in a view of `view` pixels, within [low, low + size].
		[[nodiscard]] float AxisPosition(float centre, float view, float low, float size) noexcept
		{
			if (size <= view) return low + (size - view) / 2.0f;
			return std::clamp(centre - view / 2.0f, low, low + size - view);
		}
	} // namespace

	Position CameraPositionFor(const Camera& camera, Position centre,
	                           const std::optional<CameraBounds>& bounds) noexcept
	{
		const Position view = camera.ViewSize();
		if (!bounds) return {centre.x - view.x / 2.0f, centre.y - view.y / 2.0f};
		return {AxisPosition(centre.x, view.x, bounds->topLeft.x, bounds->size.x),
		        AxisPosition(centre.y, view.y, bounds->topLeft.y, bounds->size.y)};
	}

	void FollowCamera(Camera& camera, CameraFollowState& state, Position target,
	                  const std::optional<CameraBounds>& bounds, const CameraFollowOptions& options,
	                  float seconds) noexcept
	{
		const bool first = !state.started;
		if (first)
		{
			state.exact = camera.position;
			state.started = true;
		}
		Position aim{target.x + options.offset.x, target.y + options.offset.y};
		if (options.deadZone.x > 0.0f || options.deadZone.y > 0.0f)
		{
			// Where the view is looking now; the aim moves only as far as keeps the target inside the box.
			const Position view = camera.ViewSize();
			const float halfX = std::max(options.deadZone.x, 0.0f) / 2.0f;
			const float halfY = std::max(options.deadZone.y, 0.0f) / 2.0f;
			// The first call has no view to keep still, so it starts centred on the target.
			const Position now = first ? aim : Position{state.exact.x + view.x / 2.0f, state.exact.y + view.y / 2.0f};
			aim = {std::clamp(now.x, aim.x - halfX, aim.x + halfX), std::clamp(now.y, aim.y - halfY, aim.y + halfY)};
		}
		const Position goal = CameraPositionFor(camera, aim, bounds);
		if (options.smoothing <= 0.0f)
		{
			state.exact = goal;
		}
		else if (seconds > 0.0f)
		{
			const float blend = 1.0f - std::exp(-seconds / options.smoothing);
			state.exact = {state.exact.x + (goal.x - state.exact.x) * blend,
			               state.exact.y + (goal.y - state.exact.y) * blend};
		}
		camera.position =
		    options.roundToPixels ? Position{std::round(state.exact.x), std::round(state.exact.y)} : state.exact;
	}
} // namespace engine::graphics
