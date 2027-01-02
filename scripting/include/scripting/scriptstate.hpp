#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <sol/sol.hpp>

namespace engine::scripting
{
	// The version of the Lua-facing API (Log, Time, Input, Entity, Events, Timer, World and the callbacks). It goes up
	// when a change could break an existing script: a function removed or renamed, a callback's arguments changed.
	// Adding things does not change it. A script may say which version it was written for with a top-level
	// `ApiVersion = N` field in the table it returns; one written for a newer API than this build is refused.
	inline constexpr int kScriptApiVersion = 1;

	// Keeps count of the bytes Lua has allocated and refuses allocations past a limit (Lua then raises a memory error
	// in the running script, which a protected call catches).
	struct MemoryBudget
	{
		std::size_t used = 0;
		std::size_t limit = 0;     // 0: no limit
		bool budgetActive = false; // an instruction budget is being spent (set by BudgetScope)
		std::uint64_t instructionsLeft = 0;
	};
	// Owns one Lua VM for trusted project gameplay scripts. Only base, coroutine, math, string and
	// table libraries are opened; filesystem, process and native module access stay closed. Script
	// files are read through core::Assets(), so they come from a packed archive the same way as
	// every other asset.
	//
	// Every call into Lua goes through a protected call with a traceback handler, so a script error
	// is logged with its stack and never escapes into the engine.
	class ScriptState final
	{
		MemoryBudget memory; // before `lua`: the allocator uses it from the first allocation
		sol::state lua;
		sol::object tracebackHandler;
		std::uint64_t instructionBudget = 0;
		int callDepth = 0; // nested calls into Lua; the budget applies to the outermost

		// Arms the instruction budget for the outermost call into Lua and disarms it when that call ends. The counting
		// hook itself is installed once on the main thread, so every coroutine (which copies it at creation) shares it.
		class BudgetScope
		{
			ScriptState& owner;

		public:
			explicit BudgetScope(ScriptState& state);
			BudgetScope(const BudgetScope&) = delete;
			BudgetScope& operator=(const BudgetScope&) = delete;
			~BudgetScope();
		};

	public:
		ScriptState();
		~ScriptState() = default;
		ScriptState(const ScriptState&) = delete;
		ScriptState& operator=(const ScriptState&) = delete;
		ScriptState(ScriptState&&) = delete;
		ScriptState& operator=(ScriptState&&) = delete;

		[[nodiscard]] sol::state& Lua() noexcept { return lua; }

		// Limits for runaway scripts. Both are off (0) by default.
		//
		// The instruction budget is how many Lua VM instructions one callback may run, counting everything it calls
		// (event handlers, timers it triggers directly); the outermost call from C++ owns the budget. A script that
		// goes over gets an error ("instruction budget exceeded") like any other script error, so its instance is
		// disabled and the engine goes on. It does not time native work (a huge string.rep is one instruction).
		//
		// The memory limit is the total bytes Lua may hold for this VM, counting the standard libraries and every
		// loaded script. An allocation past it fails inside the script with "not enough memory". A limit below what is
		// already in use makes every further allocation fail until garbage collection frees some.
		// The counting hook is only installed once a budget is set, so scripts pay nothing before that. Coroutines copy
		// the hook when created: set the budget before loading scripts, or coroutines made earlier stay unbudgeted.
		void SetInstructionBudget(std::uint64_t instructions) noexcept;
		void SetMemoryLimit(std::size_t bytes) noexcept { memory.limit = bytes; }
		[[nodiscard]] std::size_t MemoryUsed() const noexcept { return memory.used; }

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
			const sol::protected_function callable(sol::function(function), tracebackHandler);
			const BudgetScope budget(*this);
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
			const sol::protected_function callable(sol::function(function), tracebackHandler);
			const BudgetScope budget(*this);
			const sol::protected_function_result result = callable(std::forward<Args>(args)...);
			if (result.valid()) return sol::object(result.template get<sol::object>());
			const sol::error failure = result;
			error = failure.what();
			return std::nullopt;
		}
	};
} // namespace engine::scripting
