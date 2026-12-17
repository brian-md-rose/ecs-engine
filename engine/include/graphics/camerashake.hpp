#pragma once
#include <cstdint>

#include "core/random.hpp"
#include "graphics/camera.hpp"

// Screen shake for a Camera, in the "trauma" style: a hit adds trauma (0 to 1), the shake grows with the square of it
// so a big hit is much bigger than a small one, and it dies away on its own. Pure (no SDL), driven from a fixed
// update, and seeded, so a replay shakes the same way.
//
//     CameraShake shake;                           // keep one beside the Camera
//     shake.Add(0.4f);                             // on a hit
//     shake.Update(dt);                            // each fixed update
//     shake.Apply(camera);                         // after FollowCamera: sets camera.offset
//
// It moves Camera::offset, which is in screen pixels, so the shake is the same size at any zoom and never
// moves Camera::position (what the game follows and clamps to its map).
namespace engine::graphics
{
	struct CameraShakeOptions
	{
		float maxOffset = 6.0f; // screen pixels at full trauma
		float decayPerSecond = 1.5f; // trauma lost each second
	};

	class CameraShake
	{
		float trauma = 0.0f;
		core::Random random{0x5348'414BULL};

	public:
		CameraShakeOptions options{};

		CameraShake() = default;
		explicit CameraShake(std::uint64_t seed) : random(seed) {}

		// Adds trauma, up to 1. Negative amounts are ignored.
		void Add(float amount) noexcept;

		// Drops everything at once.
		void Stop() noexcept { trauma = 0.0f; }

		// Lets trauma die away over dt seconds.
		void Update(double dt) noexcept;

		[[nodiscard]] float Trauma() const noexcept { return trauma; }
		[[nodiscard]] bool IsShaking() const noexcept { return trauma > 0.0f; }

		// Sets camera.offset to a fresh whole-pixel jolt of up to maxOffset * trauma squared, or to 0 when still.
		void Apply(Camera& camera);
	};
} // namespace engine::graphics
