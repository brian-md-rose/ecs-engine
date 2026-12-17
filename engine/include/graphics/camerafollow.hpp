#pragma once
#include <optional>

#include "graphics/camera.hpp"
#include "graphics/transform.hpp"

// A camera that follows a point, stays inside a map, and optionally trails behind smoothly: for a top-down
// game whose world is bigger than the screen. Pure functions over a Camera, so any game decides where it calls
// them and what it follows.
namespace engine::graphics
{
	// The world rectangle the view may not leave (a map's extent), in world pixels.
	struct CameraBounds
	{
		Position topLeft{};
		Position size{};
	};

	struct CameraFollowOptions
	{
		// 0 puts the view on the target at once. Above 0 it is the time constant in seconds: the view closes
		// 63% of the gap to the target in that time, whatever the frame rate.
		float smoothing = 0.0f;
		// Added to the target, in world pixels (look a little ahead of a character, or lift the view).
		Position offset{};
		// Rounds the view to whole world pixels, so tiles and sprites do not shimmer against each other.
		bool roundToPixels = true;
		// A box around the middle of the view, in world pixels (full width and height), inside which the target can
		// move without the view following; it moves only when the target pushes against an edge. 0 follows exactly,
		// as before. With a dead zone the view depends on where it was, so keep the CameraFollowState between frames.
		Position deadZone{};
	};

	// What FollowCamera remembers between frames: the view's exact position, before rounding. Keep one beside the
	// Camera; rounding is applied only to what Camera::position shows, so a slow glide is not stalled by it.
	struct CameraFollowState
	{
		Position exact{};
		bool started = false; // false until the first call, which starts from the camera's own position
	};

	// The camera's top-left (Camera::position) that puts `centre` in the middle of the view, kept inside bounds.
	// On an axis where the bounds are smaller than the view, the bounds are centred in it instead (a small
	// room sits in the middle of the screen with the rest empty). Without bounds there is no limit.
	[[nodiscard]] Position CameraPositionFor(const Camera& camera, Position centre,
	                                         const std::optional<CameraBounds>& bounds) noexcept;

	// Moves camera.position toward the view that centres `target` (plus options.offset) inside bounds, for a
	// frame of `seconds`. Does not change the zoom or size. With smoothing 0 the result does not depend on where
	// the camera was, so it can be called every frame from the target's drawn position.
	void FollowCamera(Camera& camera, CameraFollowState& state, Position target,
	                  const std::optional<CameraBounds>& bounds, const CameraFollowOptions& options,
	                  float seconds) noexcept;
} // namespace engine::graphics
