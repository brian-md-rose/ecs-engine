#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ecs/entity.hpp"
#include "ecs/registry.hpp"
#include "ecs/typeregistry.hpp"

// Keeping copies of a prefab up to date when the prefab changes, without losing the tweaks made to a copy.
// Entities of a prefab and of its copies are matched by their PrefabPart id. A copy's tweak is anything that
// differs between the copy and the prefab as it was before the change (a three-way merge: old prefab, new prefab,
// copy). Plain functions on a Registry, so they can be tested without a window.
namespace engine::editor
{
	// Gives every entity under root (and root) a PrefabPart that has none, or whose id repeats an earlier one in
	// the tree: the root gets 1 if nothing in the tree has a number yet, and every other entity the next number
	// above the largest in the tree. Returns the entities that were given or changed a PrefabPart, so a caller can
	// undo it.
	std::vector<ecs::Entity> AssignPrefabParts(ecs::Registry& registry, ecs::Entity root);

	struct PrefabSyncResult
	{
		bool ok = false;
		std::string error;    // why not ok
		bool changed = false; // the copy's entities or components were changed
		int keptEdited = 0;   // entities the prefab dropped but the copy had edited, so they were kept
	};

	// Brings the copy under root up to date: oldText and newText are the prefab's file before and after the change.
	// Fields the copy has not changed from oldText take the value in newText; fields it has changed keep their
	// value. Entities and components new in the prefab are added; ones dropped from the prefab are removed unless
	// the copy edited them; ones the copy deleted stay deleted; ones the copy added are kept. The root's own
	// placement (parent, Transform, LocalTransform, Name) is always the copy's. Entity ids of matched entities stay,
	// so references to them from elsewhere survive. Nothing is changed if the texts or the copy can't be read; a
	// component that fails to load part-way is reported in error and the rest is still applied.
	[[nodiscard]] PrefabSyncResult SyncCopyToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                                ecs::Entity root, std::string_view oldText,
	                                                std::string_view newText);

	// How one entity of a prefab copy differs from the prefab version the copy was last updated to.
	struct PrefabOverrides
	{
		bool known = false;  // the entity is in a copy whose version is kept and has a part number
		std::string prefab;  // the prefab's name
		bool isRoot = false; // the entity is the copy's root (its placement and name are always its own)
		std::string note;    // when not known, why
		// Components whose fields differ from the prefab: the component's name and its changed fields. No fields:
		// the copy added the component (the prefab does not have it).
		std::vector<std::pair<std::string, std::vector<std::string>>> changed;
		std::vector<std::string> removed; // components the prefab has and the copy deleted
	};

	// Compares entity (in a copy of a prefab, found by walking up to its PrefabInstance) with the prefab version the
	// copy remembers. On a copy's root the placement (Transform, LocalTransform, PrefabInstance) is not compared.
	[[nodiscard]] PrefabOverrides FindOverrides(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                            ecs::Entity entity, const std::filesystem::path& prefabsFolder);

	// Puts the prefab's value back: one field (field not empty), a whole component (field empty), a component the
	// copy added is removed and one it deleted is added back. False with a reason in error if the prefab version
	// can't be read or the entity is not in a copy.
	bool RevertOverride(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity entity,
	                    const std::filesystem::path& prefabsFolder, const std::string& component,
	                    const std::string& field, std::string& error);
} // namespace engine::editor
