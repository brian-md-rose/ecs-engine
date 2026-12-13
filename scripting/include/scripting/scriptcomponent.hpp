#pragma once

#include <string>

namespace engine::scripting
{
	// Selects a Lua file for one entity. Mutable script fields live in a separate Lua table per
	// entity; this component stays plain data so it can move in the packed ECS storage.
	struct ScriptComponent
	{
		std::string asset;
		bool enabled = true;
	};
} // namespace engine::scripting
