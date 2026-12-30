#pragma once

// Private to the scripting module: how a failing script callback is reported.
#include <string>
#include <string_view>

#include "core/log.hpp"
#include "ecs/entity.hpp"

namespace engine::scripting::detail
{
	inline void LogScriptError(const std::string& asset, ecs::Entity entity, std::string_view callback,
	                           std::string_view error)
	{
		core::LogError("[LUA ERROR] Script " + asset + ", entity " + std::to_string(entity.id) + ":" +
		               std::to_string(entity.generation) + ", callback " + std::string(callback) + ": " +
		               std::string(error));
	}
} // namespace engine::scripting::detail
