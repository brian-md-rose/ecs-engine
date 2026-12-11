#include "ecs/lifetime.hpp"

#include "ecs/commandbuffer.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

namespace engine::ecs
{
	void UpdateLifetimes(Registry& registry, CommandBuffer& commands)
	{
		registry.Each<Lifetime>([&](Entity entity, Lifetime& lifetime)
		{
			if (lifetime.updates > 0) --lifetime.updates;
			if (lifetime.updates <= 0) commands.Destroy(entity);
		});
	}

	void UpdateKillOutside(Registry& registry, CommandBuffer& commands, const KillArea& area)
	{
		const float left = area.bounds.topLeft.x;
		const float top = area.bounds.topLeft.y;
		const float right = left + area.bounds.size.x;
		const float bottom = top + area.bounds.size.y;
		registry.Each<KillOutside, graphics::Transform>(
		    [&](Entity entity, const KillOutside& kill, const graphics::Transform& transform)
		{
			const float margin = kill.margin;
			const graphics::Position& p = transform.position;
			if (p.x < left - margin || p.x > right + margin || p.y < top - margin || p.y > bottom + margin)
			{
				commands.Destroy(entity);
			}
		});
	}

	void LifetimeSystem(World& world, const FrameContext&)
	{
		UpdateLifetimes(world.registry, world.commands);
	}

	void KillOutsideSystem(World& world, const FrameContext&)
	{
		const KillArea* area = world.resources.TryGet<KillArea>();
		if (area != nullptr) UpdateKillOutside(world.registry, world.commands, *area);
	}
} // namespace engine::ecs
