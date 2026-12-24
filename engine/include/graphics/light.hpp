#pragma once
#include <cstdint>

#include "graphics/color.hpp"
#include "graphics/image.hpp"

namespace engine::graphics
{
	// How a light's brightness drops from its centre to its edge.
	enum class LightFalloff : std::uint8_t
	{
		Smooth, // soft, no visible edge (the default)
		Linear, // straight line down to the edge
		Hard    // nearly full brightness, then a quick drop at the edge
	};

	// Component, with a Transform: a round light centred on the entity. Only drawn while the Renderer2D's Lighting
	// is enabled; it brightens the dark that Lighting::ambient lays over the layers below Lighting::litBelowLayer.
	struct Light
	{
		float radius = 48.0f; // world units; the light reaches this far
		Color color{255, 255, 255};
		float intensity = 1.0f;   // 0-1: how much of its colour it adds at the centre
		LightFalloff falloff = LightFalloff::Smooth;
		float flicker = 0.0f;      // 0-1: how far the intensity wavers (0.2 = down to 80%)
		float flickerSpeed = 8.0f; // wavers per second, roughly
		float flickerPhase = 0.0f; // shifts this light's waver, so lights side by side don't flicker as one
	};

	// Resource-like settings, kept on the Renderer2D (Renderer2D::Lighting()).
	struct Lighting
	{
		bool enabled = false; // off: nothing is lit or darkened and no extra drawing is done
		// What the unlit areas are multiplied by: white leaves the picture as drawn, black is pitch dark, dark blue is night.
		Color ambient{255, 255, 255};
		// Layers below this are lit; this layer and above (HUD, menus) are drawn after the light and stay bright.
		int litBelowLayer = 256;
		// The light map is drawn at 1/divisor of the logical size: 2 (the default) is softer and cheaper, 1 is crisper.
		int lightMapDivisor = 2;
		int maxLights = 64; // the nearest-to-first lights drawn per frame; any more are skipped
		float time = 0.0f;  // seconds; add the fixed step to it each update so flicker moves
	};

	// How bright a flickering light is, as a multiple of its intensity (1 for no flicker): between 1 - flicker and 1,
	// from a sum of two sines, so it depends only on the light's settings and time.
	[[nodiscard]] float FlickerFactor(const Light& light, float time) noexcept;

	// A white (grey-scale) square of size x size: brightest in the middle, 0 at and beyond the radius, so drawn
	// tinted and added it makes a light. Alpha is opaque.
	[[nodiscard]] Image MakeLightGradient(LightFalloff falloff, int size);
} // namespace engine::graphics
