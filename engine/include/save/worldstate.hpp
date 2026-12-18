#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "ecs/registry.hpp"

// What changed in the world, kept apart from the world: a game that loads one room at a time (maps::LoadMapScene,
// maps::DespawnMap) loses a room's changes when the room unloads. WorldState remembers the changes by map name and
// ecs::StableId, applies them when the room loads again, and writes them into a save's `data`.
//
//     save::WorldState world;
//     world.SetFlag("dash", 1);                       // a global flag: an ability, a boss, a story beat
//     world.Remove(registry, brokenWall);             // remember it is gone, and destroy it
//     world.SetValue("cave", 12, "open", 1);          // a value on one entity of a map
//     // after loading room "cave":
//     world.ApplyRemovals(registry, "cave");          // the broken walls stay broken
//     if (world.Value("cave", 12, "open")) { /* put the door in its open state */ }
//     doc.data.Set("world", world.ToJson());          // save
//     world.FromJson(*doc.data.Find("world"), error); // load
//
// Entities are named by the StableId the scene file gives them and the name of the map they were loaded for
// (MapOwner), so an id may repeat between maps. Entities with no StableId or no MapOwner cannot be remembered.
namespace engine::save
{
	class WorldState
	{
		std::map<std::string, std::int64_t> flags;
		std::map<std::string, std::set<std::int64_t>> removed;
		// map -> id -> key -> value
		std::map<std::string, std::map<std::int64_t, std::map<std::string, std::int64_t>>> values;

	public:
		// Global flags: named integers (0 is the same as unset for Flag, but is kept and saved).
		void SetFlag(std::string_view key, std::int64_t value = 1);
		[[nodiscard]] std::int64_t Flag(std::string_view key, std::int64_t fallback = 0) const;
		[[nodiscard]] bool HasFlag(std::string_view key) const;

		// Remembers that entity (a MapOwner and a StableId above 0) is gone from its map, and destroys it with its
		// children. False, and nothing happens, if it has no MapOwner or StableId. Call outside Registry::Each.
		bool Remove(ecs::Registry& registry, ecs::Entity entity);
		// The same bookkeeping without touching the registry.
		void MarkRemoved(std::string_view map, std::int64_t id);
		[[nodiscard]] bool IsRemoved(std::string_view map, std::int64_t id) const;
		// Destroys the loaded entities (with their children) of `map` whose StableId is marked removed. Call after
		// the map's scene has loaded. Returns how many it destroyed.
		std::size_t ApplyRemovals(ecs::Registry& registry, std::string_view map) const;

		// A named integer on one entity of a map (a door's open state, a switch, a chest's contents).
		void SetValue(std::string_view map, std::int64_t id, std::string_view key, std::int64_t value);
		[[nodiscard]] std::optional<std::int64_t> Value(std::string_view map, std::int64_t id,
		                                                std::string_view key) const;
		// Forgets everything remembered about `map` (removed ids and values), e.g. for a world reset.
		void ForgetMap(std::string_view map);

		[[nodiscard]] bool Empty() const noexcept { return flags.empty() && removed.empty() && values.empty(); }
		void Clear() noexcept;

		// {"flags": {...}, "removed": {"map": [ids]}, "values": {"map": {"id": {"key": n}}}}; an empty state writes
		// an empty object. Keys are in order, so the same state always writes the same text.
		[[nodiscard]] core::JsonValue ToJson() const;
		// Replaces this state. False with the reason in `error`, leaving this state as it was, if `json` is not
		// what ToJson writes. Missing sections are fine.
		[[nodiscard]] bool FromJson(const core::JsonValue& json, std::string& error);
	};

	// The entities that have every one of Ts, for SaveEntities: save a party or an inventory, not the whole loaded
	// world. Order is by entity.
	template <typename... Ts> [[nodiscard]] std::vector<ecs::Entity> EntitiesWith(ecs::Registry& registry)
	{
		std::vector<ecs::Entity> found;
		registry.template Each<Ts...>([&](ecs::Entity entity, const Ts&...)
		{
			found.push_back(entity);
		});
		return found;
	}
} // namespace engine::save
