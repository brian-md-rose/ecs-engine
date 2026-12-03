#include "screenchange.hpp"

#include "ecs/states.hpp"
#include "graphics/screenfade.hpp"

namespace game
{
	void ScreenChangeSystem(engine::ecs::World& world, const engine::ecs::FrameContext& context)
	{
		using engine::graphics::ScreenFade;

		auto& change = world.resources.Get<ScreenChange>();
		if (!change.enabled) return;
		auto& fade = world.resources.Get<ScreenFade>();
		auto& next = world.resources.Get<engine::ecs::NextState<Screen>>();
		const Screen current = world.resources.Get<engine::ecs::State<Screen>>().value;

		fade.Update(context.dt);

		switch (fade.GetPhase())
		{
		case ScreenFade::Phase::Clear:
		case ScreenFade::Phase::FadingIn:
			if (next.requested && *next.requested != current)
			{
				change.pending = next.requested;
				next.Clear();
				fade.FadeOut(kScreenFadeOutSeconds);
			}
			break;
		case ScreenFade::Phase::FadingOut:
			// Play goes on during the fade, so a later request (a one-shot such as game over) is the newer decision: it
			// replaces the one being waited for, as a second request would have replaced the first without a fade.
			if (next.requested) change.pending = next.requested;
			next.Clear();
			break;
		case ScreenFade::Phase::Covered:
			// Applied at the start of the next update; the picture stays black until then.
			// A request made earlier in this same update is newer than the pending one, so it stays.
			if (!next.requested) next.requested = change.pending;
			change.pending.reset();
			fade.FadeIn(kScreenFadeInSeconds);
			break;
		}
	}
} // namespace game
