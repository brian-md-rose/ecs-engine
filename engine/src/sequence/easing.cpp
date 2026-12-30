#include "sequence/easing.hpp"

#include <algorithm>

namespace engine::sequence
{
	namespace
	{
		[[nodiscard]] float OutBounce(float t) noexcept
		{
			constexpr float n = 7.5625f;
			constexpr float d = 2.75f;
			if (t < 1.0f / d) return n * t * t;
			if (t < 2.0f / d)
			{
				t -= 1.5f / d;
				return n * t * t + 0.75f;
			}
			if (t < 2.5f / d)
			{
				t -= 2.25f / d;
				return n * t * t + 0.9375f;
			}
			t -= 2.625f / d;
			return n * t * t + 0.984375f;
		}
	} // namespace

	float ApplyEase(Ease ease, float t) noexcept
	{
		t = std::clamp(t, 0.0f, 1.0f);
		switch (ease)
		{
		case Ease::Linear:
			return t;
		case Ease::InQuad:
			return t * t;
		case Ease::OutQuad:
			return 1.0f - (1.0f - t) * (1.0f - t);
		case Ease::InOutQuad:
			return t < 0.5f ? 2.0f * t * t : 1.0f - (-2.0f * t + 2.0f) * (-2.0f * t + 2.0f) / 2.0f;
		case Ease::InCubic:
			return t * t * t;
		case Ease::OutCubic:
		{
			const float u = 1.0f - t;
			return 1.0f - u * u * u;
		}
		case Ease::InOutCubic:
		{
			if (t < 0.5f) return 4.0f * t * t * t;
			const float u = -2.0f * t + 2.0f;
			return 1.0f - u * u * u / 2.0f;
		}
		case Ease::OutBack:
		{
			constexpr float c1 = 1.70158f;
			constexpr float c3 = c1 + 1.0f;
			const float u = t - 1.0f;
			return 1.0f + c3 * u * u * u + c1 * u * u;
		}
		case Ease::Smooth:
			return t * t * (3.0f - 2.0f * t);
		case Ease::OutBounce:
			return OutBounce(t);
		}
		return t;
	}

	float EaseBetween(float from, float to, float t, Ease ease) noexcept
	{
		return from + (to - from) * ApplyEase(ease, t);
	}
} // namespace engine::sequence
