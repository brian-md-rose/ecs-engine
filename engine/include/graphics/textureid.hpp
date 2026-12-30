#pragma once
#include <cstdint>

namespace engine::graphics
{
	// Names a texture the Renderer owns. 0 (kNoTexture) is never a texture.
	using TextureId = std::uint32_t;
	inline constexpr TextureId kNoTexture = 0;
} // namespace engine::graphics
