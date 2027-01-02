#include "scripting/scriptstate.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "core/assetsource.hpp"
#include "core/log.hpp"

namespace engine::scripting
{
	namespace
	{
		void* LimitedAlloc(void* userData, void* block, std::size_t oldSize, std::size_t newSize)
		{
			auto* budget = static_cast<MemoryBudget*>(userData);
			if (block == nullptr) oldSize = 0; // then oldSize is a type tag, not a size
			if (newSize == 0)
			{
				// NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
				std::free(block);
				budget->used -= oldSize;
				return nullptr;
			}
			if (newSize > oldSize && budget->limit != 0 && budget->used + (newSize - oldSize) > budget->limit)
				return nullptr; // Lua turns this into a memory error
			// NOLINTNEXTLINE(cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,misc-const-correctness)
			void* grown = std::realloc(block, newSize);
			if (grown != nullptr) budget->used = budget->used - oldSize + newSize;
			return grown;
		}

		constexpr std::uint64_t kHookInterval =
		    100; // instructions between hook calls; the budget is accurate to this many

		// Runs every kHookInterval instructions on any thread (coroutines copy the hook from their creator). Spends the
		// shared budget while one is armed, and raises a Lua error when it is gone.
		extern "C" void BudgetHook(lua_State* L, lua_Debug*)
		{
			void* userData = nullptr;
			lua_getallocf(L, &userData);
			auto* budget = static_cast<MemoryBudget*>(userData);
			if (!budget->budgetActive) return;
			if (budget->instructionsLeft > kHookInterval)
			{
				budget->instructionsLeft -= kHookInterval;
				return;
			}
			budget->instructionsLeft = 0; // stays spent, so a coroutine caller cannot swallow the error and carry on
			luaL_error(L, "instruction budget exceeded");
		}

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

	ScriptState::BudgetScope::BudgetScope(ScriptState& state) : owner(state)
	{
		if (owner.callDepth++ == 0 && owner.instructionBudget > 0)
		{
			owner.memory.budgetActive = true;
			owner.memory.instructionsLeft = owner.instructionBudget;
		}
	}

	ScriptState::BudgetScope::~BudgetScope()
	{
		--owner.callDepth;
		if (owner.callDepth == 0) owner.memory.budgetActive = false;
	}

	void ScriptState::SetInstructionBudget(std::uint64_t instructions) noexcept
	{
		instructionBudget = instructions;
		if (instructions > 0)
			lua_sethook(lua.lua_state(), BudgetHook, LUA_MASKCOUNT, static_cast<int>(kHookInterval));
		else
			lua_sethook(lua.lua_state(), nullptr, 0, 0);
	}

	ScriptState::ScriptState() : lua(sol::default_at_panic, &LimitedAlloc, &memory)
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
		const sol::protected_function chunk(compiled, tracebackHandler);
		const BudgetScope budget(*this);
		const sol::protected_function_result result = chunk();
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
		const sol::protected_function chunk(compiled, tracebackHandler);
		const BudgetScope budget(*this);
		const sol::protected_function_result result = chunk();
		if (result.valid()) return true;
		const sol::error failure = result;
		core::LogError("[LUA ERROR] Script " + std::string(name) + ": " + failure.what());
		return false;
	}
} // namespace engine::scripting
