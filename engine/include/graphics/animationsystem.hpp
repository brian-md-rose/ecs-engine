#pragma once

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"

namespace engine::graphics
{
	// Published (to subscribers of events, see ecs/events.hpp) when an Animation moves onto a different frame, so a
	// game can play a footstep when a walk cycle's foot lands. Frame is the one now shown. If one update skips frames
	// (a clip faster than the update rate), only the last is reported.
	struct AnimationFrameChanged
	{
		ecs::Entity entity;
		int frame = 0;
	};

	// Steps every Animation by context.dt and shows its frame in the entity's Sprite. Schedule it
	// in LateUpdate, after any system that picks clips (with Play), so the frame drawn is the one
	// for this update; give it a run condition to freeze animations while paused.
	void AnimationSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::graphics
