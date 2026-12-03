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

	void FollowCamera(Camera& camera, Position target, const std::optional<CameraBounds>& bounds,
	                  const CameraFollowOptions& options, float seconds) noexcept
	{
		const Position goal =
		    CameraPositionFor(camera, {target.x + options.offset.x, target.y + options.offset.y}, bounds);
		if (options.smoothing <= 0.0f || seconds <= 0.0f)
		{
			camera.position = options.smoothing <= 0.0f ? goal : camera.position;
		}
		else
		{
			const float blend = 1.0f - std::exp(-seconds / options.smoothing);
			camera.position = {camera.position.x + (goal.x - camera.position.x) * blend,
			                   camera.position.y + (goal.y - camera.position.y) * blend};
		}
		if (options.roundToPixels)
		{
			camera.position = {std::round(camera.position.x), std::round(camera.position.y)};
		}
	}
} // namespace engine::graphics
