#include "ecs/lightingsystem.hpp"

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/light.hpp"

namespace engine::ecs
{
	void LightingSystem(World& world, const FrameContext& context)
	{
		if (auto* lighting = world.resources.TryGet<graphics::Lighting>())
			lighting->time += static_cast<float>(context.dt);
	}
} // namespace engine::ecs
