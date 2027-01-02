// ScriptManager: hot reload, and carrying a script's state across a reload (CaptureState, RestoreState, Rebuild).
#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/assetsource.hpp"
#include "core/log.hpp"
#include "entityref.hpp"
#include "scripterror.hpp"
#include "scripting/scriptmanager.hpp"

namespace engine::scripting
{
	using detail::LogScriptError;

	void ScriptManager::EnableHotReload(double intervalSeconds) noexcept
	{
		reloadInterval = intervalSeconds > 0 ? intervalSeconds : 0.5;
		reloadClock = 0;
	}

	void ScriptManager::MarkBroken(const std::string& asset)
	{
		brokenAssets[asset] = Watch{core::Assets().Stamp(asset), std::nullopt};
	}

	std::size_t ScriptManager::ReloadChanged()
	{
		std::vector<std::string> changed;
		// A changed stamp that is then seen unchanged on the next check means the write has finished.
		auto look = [&changed](const std::string& asset, std::optional<std::int64_t>& stamp,
		                       std::optional<std::optional<std::int64_t>>& pending)
		{
			const std::optional<std::int64_t> now = core::Assets().Stamp(asset);
			if (now == stamp)
			{
				pending.reset();
				return;
			}
			if (pending.has_value() && *pending == now)
				changed.push_back(asset);
			else
				pending = now;
		};
		for (auto& [asset, definition] : definitions)
			look(asset, definition.stamp, definition.pendingStamp);
		// Scripts that failed to load are watched too: fix the typo, save, and the entities using it start working.
		for (auto& [asset, watch] : brokenAssets)
			look(asset, watch.stamp, watch.pendingStamp);
		std::size_t reloaded = 0;
		for (const std::string& asset : changed)
			if (Reload(asset)) ++reloaded;
		return reloaded;
	}

	// Plain data only: booleans, numbers, strings, and tables of them (so it can go into a save file). Depth-limited,
	// which also rejects a table that contains itself.
	bool ScriptManager::IsPlainData(const sol::object& value, int depth)
	{
		// Checked with a work list, not recursion: each nested table would otherwise sit on the Lua stack (which has
		// only a few free slots in a C function), and 16 levels overran it. Depth and node count are capped, which
		// also rejects a table that contains itself and a shared sub-table that is expanded once per path.
		constexpr int kMaxDepth = 16;
		constexpr std::size_t kMaxTables = 10000;
		auto scalar = [](const sol::object& item)
		{
			const sol::type type = item.get_type();
			return type == sol::type::lua_nil || type == sol::type::boolean || type == sol::type::number ||
			       type == sol::type::string;
		};
		if (scalar(value)) return true;
		if (value.get_type() != sol::type::table) return false;

		std::vector<std::pair<sol::table, int>> pending;
		pending.emplace_back(value.as<sol::table>(), depth);
		std::size_t visited = 0;
		while (!pending.empty())
		{
			// NOLINTNEXTLINE(misc-const-correctness)
			sol::table table = std::move(pending.back().first);
			const int level = pending.back().second; // not a structured binding: older Clang can't capture those
			pending.pop_back();
			if (level > kMaxDepth || ++visited > kMaxTables) return false;
			bool ok = true;
			table.for_each([&](const sol::object& key, const sol::object& item)
			{
				if (!ok) return;
				const sol::type keyType = key.get_type();
				const bool isTable = item.get_type() == sol::type::table;
				if ((keyType != sol::type::string && keyType != sol::type::number) || (!isTable && !scalar(item)))
					ok = false;
				else if (isTable)
					pending.emplace_back(item.as<sol::table>(), level + 1);
			});
			if (!ok) return false;
		}
		return true;
	}

	std::optional<sol::table> ScriptManager::CaptureState(ecs::Entity entity)
	{
		const auto found = instances.find(entity);
		if (found == instances.end() || found->second.failed) return std::nullopt;
		Instance& instance = found->second;
		return SaveInstanceState(entity, instance);
	}

	std::optional<sol::table> ScriptManager::SaveInstanceState(ecs::Entity entity, Instance& instance)
	{
		const sol::object save = instance.table.get<sol::object>("SaveState");
		if (!save.is<sol::function>()) return std::nullopt;
		std::string error;
		const ecs::Entity previousOwner = currentOwner;
		currentOwner = instance.global ? instance.key : entity; // anything SaveState subscribes belongs to the script
		const std::optional<sol::object> value = state.CallReturning(save, error, instance.table);
		currentOwner = previousOwner;
		if (!value)
		{
			LogScriptError(instance.asset, entity, "SaveState", error);
			return std::nullopt;
		}
		if (!value->is<sol::table>() || !IsPlainData(*value, 0))
		{
			LogScriptError(
			    instance.asset, entity, "SaveState",
			    "must return a table of booleans, numbers, strings and tables (no functions, entities or cycles)");
			return std::nullopt;
		}
		return value->as<sol::table>();
	}

	bool ScriptManager::RestoreState(ecs::Entity entity, const sol::table& saved)
	{
		const auto found = instances.find(entity);
		if (found == instances.end() || found->second.failed) return false;
		Invoke(entity, found->second, "LoadState", saved);
		return !found->second.failed;
	}

	// Replaces an instance's table with a new one made from the (already reloaded) definition.
	void ScriptManager::Rebuild(ecs::Entity entity, Instance& instance)
	{
		std::optional<sol::table> saved;
		if (!instance.failed && instance.table.valid()) saved = SaveInstanceState(entity, instance);
		RemoveOwned(entity);
		const bool wasStarted = instance.started && !instance.failed;
		const bool wasActive = instance.active;
		std::optional<Instance> fresh = MakeInstance(instance.asset, instance.global ? ecs::Entity::Null : entity);
		if (!fresh) return; // can't happen: the definition was just stored
		fresh->global = instance.global;
		fresh->key = instance.key;
		instance = std::move(*fresh);
		instance.started = wasStarted;
		instance.active = wasActive;
		Invoke(entity, instance, "OnCreate");
		if (saved && !instance.failed) Invoke(entity, instance, "LoadState", *saved);
	}

	bool ScriptManager::Reload(const std::string& asset)
	{
		// Read the stamp before the file: a write that lands after this makes the stamp differ next check, so it is
		// picked up instead of being recorded as already loaded.
		const std::optional<std::int64_t> stampBefore = core::Assets().Stamp(asset);
		std::string error;
		const std::optional<sol::object> value = state.Evaluate(asset, error);
		if (!value || !value->is<sol::table>() || !AcceptsApiVersion(asset, value->as<sol::table>()))
		{
			if (value && !value->is<sol::table>())
				core::LogError("[LUA ERROR] Script " + asset + " must return a table of callbacks");
			core::LogError("[LUA] Reload of " + asset + " failed; the old version keeps running");
			if (const auto it = definitions.find(asset); it != definitions.end())
				it->second.stamp = stampBefore; // don't retry until the file changes again
			else
				MarkBroken(asset);
			return false;
		}
		definitions[asset] = CachedScript{value->as<sol::table>(), stampBefore, std::nullopt};
		brokenAssets.erase(asset);
		core::LogInfo("[LUA] Reloaded " + asset);
		// Rebuilding runs script callbacks. Nothing a script can call adds to `instances` or `globals` (entities are
		// only destroyed through the deferred command buffer, and AddGlobalScript is C++ only), so iterating is safe.
		// In entity order, not the map's order (which differs between standard libraries), so the scripts of a
		// reloaded asset restart in the same order everywhere.
		std::vector<ecs::Entity> affected;
		for (const auto& [entity, instance] : instances)
			if (instance.asset == asset) affected.push_back(entity);
		std::sort(affected.begin(), affected.end(), [](ecs::Entity a, ecs::Entity b)
		{
			return a.id != b.id ? a.id < b.id : a.generation < b.generation;
		});
		for (const ecs::Entity entity : affected)
		{
			const auto found = instances.find(entity);
			if (found != instances.end()) Rebuild(entity, found->second);
		}
		for (auto& global : globals)
			if (global->asset == asset) Rebuild(global->key, *global);
		return true;
	}

} // namespace engine::scripting
