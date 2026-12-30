#pragma once

#include <cstdint>

namespace engine::sequence
{
	// How a tween moves between its two values. Linear is a steady pace; In starts slow, Out ends slow, InOut does
	// both. OutBack overshoots a little before settling, OutBounce lands with a few bounces, and Smooth (smoothstep,
	// 3t^2 - 2t^3) eases both ends gently.
	enum class Ease : std::uint8_t
	{
		Linear,
		InQuad,
		OutQuad,
		InOutQuad,
		InCubic,
		OutCubic,
		InOutCubic,
		OutBack,
		OutBounce,
		Smooth,
	};

	// The eased progress for t in [0, 1] (clamped): 0 at the start and 1 at the end for every Ease. In between it
	// can leave [0, 1] (OutBack overshoots).
	[[nodiscard]] float ApplyEase(Ease ease, float t) noexcept;

	// from + (to - from) * ApplyEase(ease, t).
	[[nodiscard]] float EaseBetween(float from, float to, float t, Ease ease = Ease::Linear) noexcept;
} // namespace engine::sequence
