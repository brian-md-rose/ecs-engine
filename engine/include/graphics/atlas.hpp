#pragma once
#include <span>
#include <vector>

#include "graphics/image.hpp"

namespace engine::graphics
{
	// Many small images packed into one, so everything can be drawn from a single texture in a
	// single call. Besides the packed images it holds one opaque white pixel (solid), which
	// untextured shapes sample so they can share the texture.
	struct Atlas
	{
		Image image;
		std::vector<PixelRect> regions; // where each input image went, in input order
		PixelRect solid;                // a 1 x 1 opaque white pixel
	};

	// Renderer plumbing (Internal, docs/api-stability.md). The old names in engine::graphics forward for one release.
	namespace detail
	{
		// image with every pixel white and its alpha kept: tinted, it draws a sprite as one flat colour.
		[[nodiscard]] Image SilhouetteOf(const Image& image);

		// image with white, opaque pixels only where image is fully transparent but has a visible pixel (alpha above 0)
		// next to it, up, down, left or right: a one-pixel outline just outside the shape. Pixels at the very edge of the
		// image count their missing neighbours as transparent.
		[[nodiscard]] Image OutlineOf(const Image& image);

		// Atlases are this wide, or as wide as the widest image if that is wider.
		inline constexpr int kAtlasWidth = 256;
	} // namespace detail
	[[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline Image SilhouetteOf(const Image& image)
	{
		return detail::SilhouetteOf(image);
	}
	[[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline Image OutlineOf(const Image& image)
	{
		return detail::OutlineOf(image);
	}
	[[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]]
	inline constexpr int kAtlasWidth = detail::kAtlasWidth;

	// Packs images into rows ("shelves"), tallest first, with a pixel of transparent space
	// around each so that neighbours never bleed into each other when drawn. Pure: no SDL.
	[[nodiscard]] Atlas PackAtlas(std::span<const Image* const> images);
} // namespace engine::graphics
