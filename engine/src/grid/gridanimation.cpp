#include "grid/gridanimation.hpp"

#include "ecs/registry.hpp"
#include "graphics/sprite.hpp"

namespace engine::grid
{
	const graphics::Clip& FacingClips::For(Direction facing) const noexcept
	{
		switch (facing)
		{
		case Direction::Up:
			return up;
		case Direction::Left:
			return left;
		case Direction::Right:
			return right;
		case Direction::Down:
		case Direction::None:
			break;
		}
		return down;
	}

	bool IsMirrored(const GridActorAnimations& animations, const GridActor& actor) noexcept
	{
		return animations.mirrorLeft && actor.facing == Direction::Left;
	}

	const graphics::Clip& ClipFor(const GridActorAnimations& animations, const GridActor& actor,
	                              const GridMotion& motion) noexcept
	{
		// A mirrored Left is the Right clip.
		const Direction facing = IsMirrored(animations, actor) ? Direction::Right : actor.facing;
		if (motion.stepping == Direction::None) return animations.idle.For(facing);
		return animations.hasRun && motion.running ? animations.run.For(facing) : animations.walk.For(facing);
	}

	void GridActorAnimationSystem(ecs::World& world, const ecs::FrameContext&)
	{
		world.registry.Each<GridActor, GridActorAnimations, graphics::Animation>(
		    [&](ecs::Entity entity, const GridActor& actor, const GridActorAnimations& animations,
		        graphics::Animation& animation)
		{
			const GridMotion* motion = world.registry.TryGetComponent<GridMotion>(entity);
			animation =
			    graphics::Play(animation, ClipFor(animations, actor, motion != nullptr ? *motion : GridMotion{}));
			if (auto* sprite = world.registry.TryGetComponent<graphics::Sprite>(entity))
				sprite->flipX = IsMirrored(animations, actor);
		});
	}
} // namespace engine::grid
