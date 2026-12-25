#pragma once
#include <string>

namespace engine::ecs
{
	// Component: on the root of an entity tree that the editor made from a prefab, the name of the prefab (the
	// file `<name>.json` in the assets' prefabs folder). A game ignores it; the editor uses it to apply the tree back
	// to the prefab, to revert it, or to update it when the prefab changes.
	struct PrefabInstance
	{
		std::string name;
		// Which version of the prefab file this copy was last made from or updated to (a short hash of its text; empty
		// if unknown). The editor keeps each version in the prefabs' `.history` folder, so it can update a copy later.
		std::string base = {};
	};
} // namespace engine::ecs
