#pragma once
#include <cstdint>

#include "graphics/blend.hpp"
#include "graphics/color.hpp"
#include "graphics/image.hpp"

namespace engine::graphics
{
	// Component: a picture cut from the Renderer2D's atlas, drawn at its entity's Transform (the
	// picture's top-left) at its own size. Positions are rounded to whole logical pixels, so
	// pixel art stays sharp.
	struct Sprite
	{
		PixelRect source{};     // the part of the atlas to draw
		Color tint{};           // multiplies the picture's colours; white leaves them as drawn
		std::uint8_t layer = 0; // as Shape::layer: shapes, sprites and text share one order
		bool flipX = false;     // mirrored left to right
		// The size to draw at, in world units (so the camera's zoom applies). 0 draws the picture at its own
		// size; set one or both to stretch it, for the pieces of a panel or a bar that fills.
		int width = 0;
		int height = 0;
		BlendMode blend = BlendMode::Alpha; // Additive adds the picture to what is behind it, for glows
	};

	// Component: draws this entity's sprite in order of its bottom edge within its layer, so what stands lower on the
	// screen is drawn over what stands higher (a character walks behind a tree and in front of the next one).
	// Within a layer, everything without YSort (tiles, shapes, text) is drawn first, then the y-sorted sprites, top
	// to bottom; entities with equal keys keep their usual order. Layers still order first.
	struct YSort
	{
		// Added to the sprite's bottom edge, in pixels at zoom 1 (negative sorts by a point above the feet, so a
		// tall tree sprite sorts by its trunk).
		float offset = 0.0f;
	};
} // namespace engine::graphics
