#include "scripting/scriptstate.hpp"

#include <string>

#include "core/assetsource.hpp"
#include "core/log.hpp"

namespace engine::scripting
{
	namespace
	{
		// Appends a Lua traceback to the error message.
		int AddTraceback(lua_State* L)
		{
			const char* message = lua_tostring(L, 1);
			if (message == nullptr)
			{
				lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
				message = lua_tostring(L, -1);
			}
			luaL_traceback(L, L, message, 1);
			return 1;
		}
	} // namespace

	ScriptState::ScriptState()
	{
		lua.open_libraries(sol::lib::base, sol::lib::coroutine, sol::lib::math, sol::lib::string, sol::lib::table);
		// The base library includes filesystem helpers even when io and package are closed.
		lua["dofile"] = sol::lua_nil;
		lua["loadfile"] = sol::lua_nil;
		tracebackHandler = sol::make_object(lua, &AddTraceback);
	}

	std::optional<sol::object> ScriptState::Evaluate(const std::filesystem::path& file, std::string& error)
	{
		const std::optional<std::string> text = core::ReadAssetText(file);
		if (!text)
		{
			error = "cannot read script asset";
			core::LogError("[LUA ERROR] Script " + file.generic_string() + ": " + error);
			return std::nullopt;
		}
		const std::string chunkName = "@" + file.generic_string();
		const sol::load_result loaded = lua.load_buffer(text->data(), text->size(), chunkName.c_str());
		if (!loaded.valid())
		{
			const sol::error failure = loaded;
			error = failure.what();
			core::LogError("[LUA ERROR] Script " + file.generic_string() + " failed to compile: " + error);
			return std::nullopt;
		}
		const sol::function compiled = loaded.get<sol::function>();
		sol::protected_function chunk(compiled, tracebackHandler);
		sol::protected_function_result result = chunk();
		if (!result.valid())
		{
			const sol::error failure = result;
			error = failure.what();
			core::LogError("[LUA ERROR] Script " + file.generic_string() + " failed to run: " + error);
			return std::nullopt;
		}
		return sol::object(result.get<sol::object>());
	}

	bool ScriptState::ExecuteFile(const std::filesystem::path& file)
	{
		std::string error;
		return Evaluate(file, error).has_value();
	}

	bool ScriptState::ExecuteString(std::string_view source, std::string_view name)
	{
		const std::string chunkName = "=" + std::string(name);
		const sol::load_result loaded = lua.load_buffer(source.data(), source.size(), chunkName.c_str());
		if (!loaded.valid())
		{
			const sol::error failure = loaded;
			core::LogError("[LUA ERROR] Script " + std::string(name) + " failed to compile: " + failure.what());
			return false;
		}
		const sol::function compiled = loaded.get<sol::function>();
		sol::protected_function chunk(compiled, tracebackHandler);
		const sol::protected_function_result result = chunk();
		if (result.valid()) return true;
		const sol::error failure = result;
		core::LogError("[LUA ERROR] Script " + std::string(name) + ": " + failure.what());
		return false;
	}
} // namespace engine::scripting
