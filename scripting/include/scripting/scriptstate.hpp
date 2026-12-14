#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <sol/sol.hpp>

namespace engine::scripting
{
	// Owns one Lua VM for trusted project gameplay scripts. Only base, coroutine, math, string and
	// table libraries are opened; filesystem, process and native module access stay closed. Script
	// files are read through core::Assets(), so they come from a packed archive the same way as
	// every other asset.
	//
	// Every call into Lua goes through a protected call with a traceback handler, so a script error
	// is logged with its stack and never escapes into the engine.
	class ScriptState final
	{
		sol::state lua;
		sol::object tracebackHandler;

	public:
		ScriptState();
		ScriptState(const ScriptState&) = delete;
		ScriptState& operator=(const ScriptState&) = delete;
		ScriptState(ScriptState&&) = delete;
		ScriptState& operator=(ScriptState&&) = delete;

		[[nodiscard]] sol::state& Lua() noexcept { return lua; }

		// The handler to give a sol::protected_function (`function.handler)`) so errors
		// carry a Lua traceback.
		[[nodiscard]] const sol::object& TracebackHandler() const noexcept { return tracebackHandler; }

		// Runs a script asset or string. On failure the error (with traceback) is logged and false
		// is returned.
		[[nodiscard]] bool ExecuteFile(const std::filesystem::path& file);
		[[nodiscard]] bool ExecuteString(std::string_view source, std::string_view name = "<string>");

		// Runs a script asset and returns the single value it returns. nullopt (error logged, and
		// put in `error`) if it can't be read, doesn't compile, or fails when run.
		[[nodiscard]] std::optional<sol::object> Evaluate(const std::filesystem::path& file, std::string& error);

		// Calls a Lua function with the traceback handler. `error` holds the message on failure.
		template <typename... Args>
		[[nodiscard]] bool Call(const sol::object& function, std::string& error, Args&&... args)
		{
			sol::protected_function callable(sol::function(function), tracebackHandler);
			const sol::protected_function_result result = callable(std::forward<Args>(args)...);
			if (result.valid()) return true;
			const sol::error failure = result;
			error = failure.what();
			return false;
		}

		// Like Call, but returns the single value the function returned. nullopt (with `error` set) on failure.
		template <typename... Args>
		[[nodiscard]] std::optional<sol::object> CallReturning(const sol::object& function, std::string& error,
		                                                       Args&&... args)
		{
			sol::protected_function callable(sol::function(function), tracebackHandler);
			sol::protected_function_result result = callable(std::forward<Args>(args)...);
			if (result.valid()) return sol::object(result.template get<sol::object>());
			const sol::error failure = result;
			error = failure.what();
			return std::nullopt;
		}
	};
} // namespace engine::scripting
