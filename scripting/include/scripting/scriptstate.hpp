#pragma once

#include <filesystem>
#include <string_view>

#include <sol/sol.hpp>

namespace engine::scripting
{
	// Owns one Lua VM for trusted project gameplay scripts. Only base, coroutine, math, string and
	// table libraries are opened; filesystem, process and native module access stay closed.
	class ScriptState final
	{
		sol::state lua;

	public:
		ScriptState();
		ScriptState(const ScriptState&) = delete;
		ScriptState& operator=(const ScriptState&) = delete;
		ScriptState(ScriptState&&) = delete;
		ScriptState& operator=(ScriptState&&) = delete;

		[[nodiscard]] sol::state& Lua() noexcept { return lua; }
		[[nodiscard]] bool ExecuteFile(const std::filesystem::path& file);
		[[nodiscard]] bool ExecuteString(std::string_view source, std::string_view name = "<string>");
	};
} // namespace engine::scripting
