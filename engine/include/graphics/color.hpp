#pragma once
#include <cstdint>

namespace engine::graphics
{
	struct Color
	{
		std::uint8_t r = 255;
		std::uint8_t g = 255;
		std::uint8_t b = 255;
		std::uint8_t a = 255; // opacity: 255 solid, 0 invisible. Drawn with alpha blending; a tint multiplies it
	};
} // namespace engine::graphics
