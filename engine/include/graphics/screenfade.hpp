#pragma once
#include <algorithm>
#include <cmath>

#include "graphics/color.hpp"

namespace engine::graphics
{
	// A full-screen colour that fades in over the picture and back out again: the engine's first screen effect,
	// for changing scenes. Pure (no SDL), so the timing can be tested directly; Renderer::FillScreen draws it.
	//
	// Resource, driven by one system calling Update each fixed update:
	//   FadeOut(s): from the current opacity to fully covered in s seconds  (Clear/FadingIn -> FadingOut -> Covered)
	//   FadeIn(s):  from the current opacity to clear in s seconds          (Covered/FadingOut -> FadingIn -> Clear)
	// A change of scene happens while Covered, where nothing of the old or new scene shows.
	class ScreenFade
	{
	public:
		enum class Phase
		{
			Clear,
			FadingOut,
			Covered,
			FadingIn
		};

		Color color{0, 0, 0};

	private:
		Phase phase = Phase::Clear;
		float opacity = 0.0f; // 0 = nothing drawn, 1 = the whole screen is `color`
		float perSecond = 0.0f;

	public:
		// Starts covering the screen over `seconds` (0 or less: at once). Without effect while already covered
		// or fading out.
		void FadeOut(float seconds) noexcept
		{
			if (phase == Phase::Covered || phase == Phase::FadingOut) return;
			phase = Phase::FadingOut;
			perSecond = seconds > 0.0f ? 1.0f / seconds : 0.0f;
			if (seconds <= 0.0f) Settle(1.0f);
		}

		// Starts uncovering the screen over `seconds` (0 or less: at once). Without effect while already clear or
		// fading in.
		void FadeIn(float seconds) noexcept
		{
			if (phase == Phase::Clear || phase == Phase::FadingIn) return;
			phase = Phase::FadingIn;
			perSecond = seconds > 0.0f ? 1.0f / seconds : 0.0f;
			if (seconds <= 0.0f) Settle(0.0f);
		}

		// A flash: the whole screen is `flashColor` at once, then fades away over `seconds`. For a hit, a lightning
		// strike or a pickup. Replaces whatever fade was running.
		void Flash(Color flashColor, float seconds) noexcept
		{
			color = flashColor;
			Settle(1.0f);
			FadeIn(seconds);
		}

		// Covers the screen at once, with no fade, e.g. to start a game from black.
		void Cover() noexcept { Settle(1.0f); }

		void Update(double dt) noexcept
		{
			const float step = perSecond * static_cast<float>(dt);
			if (phase == Phase::FadingOut)
			{
				opacity += step;
				if (opacity >= 1.0f) Settle(1.0f);
			}
			else if (phase == Phase::FadingIn)
			{
				opacity -= step;
				if (opacity <= 0.0f) Settle(0.0f);
			}
		}

		[[nodiscard]] Phase GetPhase() const noexcept { return phase; }
		[[nodiscard]] float Opacity() const noexcept { return std::clamp(opacity, 0.0f, 1.0f); }
		[[nodiscard]] bool IsCovered() const noexcept { return phase == Phase::Covered; }
		[[nodiscard]] bool IsClear() const noexcept { return phase == Phase::Clear; }
		// 0-255 for drawing.
		[[nodiscard]] unsigned char Alpha() const noexcept
		{
			return static_cast<unsigned char>(std::lround(Opacity() * 255.0f));
		}

	private:
		void Settle(float to) noexcept
		{
			opacity = to;
			phase = to >= 1.0f ? Phase::Covered : Phase::Clear;
			perSecond = 0.0f;
		}
	};
} // namespace engine::graphics
