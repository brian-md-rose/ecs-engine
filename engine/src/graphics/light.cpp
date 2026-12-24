#include "graphics/light.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace engine::graphics
{
	float FlickerFactor(const Light& light, float time) noexcept
	{
		const float amount = std::clamp(light.flicker, 0.0f, 1.0f);
		if (amount <= 0.0f) return 1.0f;
		const float t = time * light.flickerSpeed * 2.0f * std::numbers::pi_v<float> + light.flickerPhase;
		// Two sines at unrelated rates, 0 to 1 in all.
		const float wave = 0.5f + 0.3f * std::sin(t) + 0.2f * std::sin(t * 2.37f + 1.3f);
		return 1.0f - amount * (1.0f - std::clamp(wave, 0.0f, 1.0f));
	}

	Image MakeLightGradient(LightFalloff falloff, int size)
	{
		Image image(size, size);
		const float middle = static_cast<float>(size) * 0.5f;
		for (int y = 0; y < image.Height(); ++y)
		{
			for (int x = 0; x < image.Width(); ++x)
			{
				const float dx = (static_cast<float>(x) + 0.5f - middle) / middle;
				const float dy = (static_cast<float>(y) + 0.5f - middle) / middle;
				const float distance = std::min(std::sqrt(dx * dx + dy * dy), 1.0f);
				float brightness = 0.0f;
				switch (falloff)
				{
				case LightFalloff::Linear:
					brightness = 1.0f - distance;
					break;
				case LightFalloff::Hard:
					brightness = distance < 0.8f ? 1.0f : (1.0f - distance) / 0.2f;
					break;
				case LightFalloff::Smooth:
				default:
				{
					const float inverse = 1.0f - distance * distance;
					brightness = inverse * inverse;
					break;
				}
				}
				const auto level = static_cast<std::uint8_t>(std::lround(std::clamp(brightness, 0.0f, 1.0f) * 255.0f));
				image.Set(x, y, {level, level, level, 255});
			}
		}
		return image;
	}
} // namespace engine::graphics
