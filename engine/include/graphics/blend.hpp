#pragma once
#include <cstdint>

namespace engine::graphics
{
	// How a shape, sprite or particle is combined with what is already on the screen.
	enum class BlendMode : std::uint8_t
	{
		Alpha,   // the usual: drawn over, more or less see-through by its alpha
		Additive // its colours are added to the picture (alpha scales them): glows, fire, light beams
	};
} // namespace engine::graphics
