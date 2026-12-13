#include "scripting/scriptstate.hpp"

#include <string>

#include "core/log.hpp"

namespace engine::scripting
{
	ScriptState::ScriptState()
	{
		lua.open_libraries(sol::lib::base, sol::lib::coroutine, sol::lib::math, sol::lib::string, sol::lib::table);
		// The base library includes filesystem helpers even when io and package are closed.
		lua["dofile"] = sol::lua_nil;
		lua["loadfile"] = sol::lua_nil;
	}

	bool ScriptState::ExecuteFile(const std::filesystem::path& file)
	{
		const sol::protected_function_result result = lua.safe_script_file(file.string());
		if (result.valid()) return true;
		const sol::error error = result;
		core::LogError("[LUA ERROR] Script " + file.string() + ": " + error.what());
		return false;
	}

	bool ScriptState::ExecuteString(std::string_view source, std::string_view name)
	{
		const sol::protected_function_result result = lua.safe_script(std::string(source), std::string(name));
		if (result.valid()) return true;
		const sol::error error = result;
		core::LogError("[LUA ERROR] Script " + std::string(name) + ": " + error.what());
		return false;
	}
} // namespace engine::scripting
