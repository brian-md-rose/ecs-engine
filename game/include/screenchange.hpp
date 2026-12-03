#pragma once
#include <optional>

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "gameflow.hpp"

namespace game
{
	inline constexpr float kScreenFadeOutSeconds = 0.25f;
	inline constexpr float kScreenFadeInSeconds = 0.25f;

	// Resource: fades to black between screens. When enabled, a request for another Screen (NextState<Screen>) is held
	// back while the picture fades out; the screen changes while it is fully black, and then the picture fades in.
	// Off by default so tests and the editor's play world change screens at once; main turns it on.
	struct ScreenChange
	{
		bool enabled = false;
		std::optional<Screen> pending; // the screen to go to once covered
	};

	// Needs the ScreenChange resource and engine::graphics::ScreenFade. Runs last in LateUpdate, after everything that
	// can ask for a screen in this update. During the fade-out a later request replaces the pending one (the latest wins).
	void ScreenChangeSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context);
} // namespace game
