// Uses only engine::core: no SDL include path, so this fails to build if core needs SDL.
#include <cstdio>

#include "core/version.hpp"
#include "ecs/registry.hpp"

namespace
{
	struct Position
	{
		float x = 0.0f;
	};
} // namespace

int main()
{
	engine::ecs::Registry registry;
	const engine::ecs::Entity e = registry.Create();
	registry.Add<Position>(e, 1.0f);
	int count = 0;
	registry.Each<Position>([&](engine::ecs::Entity, Position&) { ++count; });
	std::printf("engine %s, %d entity\n", engine::kVersionString, count);
	return count == 1 ? 0 : 1;
}
