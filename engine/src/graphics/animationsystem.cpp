#include "graphics/animationsystem.hpp"

#include "ecs/entity.hpp"
#include "graphics/animation.hpp"
#include "graphics/sprite.hpp"

namespace engine::graphics
{
	void AnimationSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		const auto dt = static_cast<float>(context.dt);
		world.registry.Each<Animation, Sprite>(
		    [&events = world.events, dt](ecs::Entity entity, Animation& animation, Sprite& sprite)
		{
			const int before = AnimationFrame(animation);
			animation = Advance(animation, dt);
			sprite.source = AnimationSource(animation);
			const int after = AnimationFrame(animation);
			if (after != before) events.Publish(AnimationFrameChanged{.entity = entity, .frame = after});
		});
	}
} // namespace engine::graphics
