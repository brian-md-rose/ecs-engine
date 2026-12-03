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
				change.pending = *next.requested;
				next.Clear();
				fade.FadeOut(kScreenFadeOutSeconds);
			}
			break;
		case ScreenFade::Phase::FadingOut:
			next.Clear();
			break;
		case ScreenFade::Phase::Covered:
			// Applied at the start of the next update; the picture stays black until then.
			if (change.pending) next.Set(*change.pending);
			change.pending.reset();
			fade.FadeIn(kScreenFadeInSeconds);
			break;
		}
	}
} // namespace game
