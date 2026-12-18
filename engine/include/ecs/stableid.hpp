#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "ecs/registry.hpp"

// Stable ids: a number that names an entity across unloads, reloads and edits, so a save file can say "the door in
// this room is open" without leaning on where the door sits in the room. An Entity (index and generation) changes
// from run to run, and the `id` in a scene file is only the entity's place in that file, renumbered on every save;
// a StableId is kept in the scene file as an ordinary component and does not change when the scene is edited.
//
//     registry.Add<ecs::StableId>(door, ecs::StableId{.value = 7});
//     const ecs::Entity found = ecs::FindByStableId(registry, 7);
//
// An id is unique within the entities loaded together (a scene, the entities of one map). Two maps may use the same
// number, so a game keys saved state by the map's name and the id. The editor gives every entity it creates the next
// free id and gives copies new ones. A scene file with no StableId components loads as before.
namespace engine::ecs
{
	// Component: the entity's stable id. 0 means none yet. Registered for scenes as "StableId".
	struct StableId
	{
		std::int64_t value = 0;
	};

	// The entity that has this id, or Entity::Null if none does (or id is 0 or less). Scans every StableId, so keep
	// the result instead of asking every frame. With the same id on two entities, the first found is returned;
	// FindDuplicateStableId reports that.
	[[nodiscard]] Entity FindByStableId(const Registry& registry, std::int64_t id);

	// The largest id in use, or 0 if there are none.
	[[nodiscard]] std::int64_t MaxStableId(const Registry& registry);

	// Gives entity the next free id (one above the largest in use), replacing a StableId it has. Returns the id.
	std::int64_t AssignStableId(Registry& registry, Entity entity);

	// Makes ids unique and non-zero: an entity with a StableId of 0, or that repeats one an earlier entity (by index)
	// holds, gets the next free id; the first holder of a repeated id keeps it. With addMissing, entities that have no
	// StableId get one as well. Returns how many were changed. The editor calls it with addMissing when it saves, so
	// an old scene gets its ids the first time it is saved.
	std::size_t EnsureStableIds(Registry& registry, bool addMissing = false);

	// For copies and pasted entities: gives each of `entities` that has a StableId a new id if it is 0 or if an
	// entity outside `entities` has the same one. Returns how many were changed.
	std::size_t RenumberStableIds(Registry& registry, std::span<const Entity> entities);
	// A fixed order for "the first one" lookups (the first spawn, the first portal touched, the water zone that
	// applies). Entity numbers are reused after a destroy, so the order of entities in the registry differs between
	// loading a room the first time and the second; this order does not. a comes before b when: it has a StableId and b
	// has none, or both do and a's is smaller; else (neither has one) when its Transform is higher, then further left;
	// else (no Transform on one or both, or the same place) by entity id, the one fallback that can change with reuse.
	// Give entities you look up a StableId (the editor does) or distinct positions to be fully independent of reuse.
	[[nodiscard]] bool SceneOrderLess(const Registry& registry, Entity a, Entity b);

	// `entities` sorted by SceneOrderLess.
	[[nodiscard]] std::vector<Entity> InSceneOrder(const Registry& registry, std::span<const Entity> entities);
} // namespace engine::ecs
