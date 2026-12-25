#pragma once
#include <cstdint>

namespace engine::ecs
{
	// Component: on every entity of a prefab and of its copies, a number that is unique within the prefab and never
	// reused (the root is 1; entities added to the prefab later get the next free number). It is how the editor
	// tells which entity of a copy is which entity of the prefab, however the prefab's tree changes. A game ignores it.
	struct PrefabPart
	{
		std::int64_t id = 0;
	};
} // namespace engine::ecs
