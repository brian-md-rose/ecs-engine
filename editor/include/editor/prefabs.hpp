#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "ecs/entity.hpp"
#include "ecs/registry.hpp"
#include "ecs/typeregistry.hpp"

// Basic prefabs: an entity tree saved as a file in a prefabs folder (the assets folder's `prefabs`), and put into a
// scene again as copies. A copy remembers where it came from by a PrefabInstance on its root, so it can be applied
// back to the prefab or reverted to it. Plain functions on a Registry, so they can be tested without a window.
// A file is the same text as the clipboard's copy (see CopyTrees), so a prefab can be read and edited by hand.
namespace engine::editor
{
	// Where the prefabs of an assets folder are.
	[[nodiscard]] std::filesystem::path PrefabFolder(const std::filesystem::path& assetsFolder);

	// A name that is safe to use as a file name: not empty, no folders or dots, no ".json" (that is added).
	[[nodiscard]] bool IsValidPrefabName(const std::string& name);

	// The prefabs in folder, by name (without ".json"), sorted.
	[[nodiscard]] std::vector<std::string> ListPrefabs(const std::filesystem::path& folder);

	// Saves root and everything under it as `<name>.json` in folder (made if needed, an existing file replaced), and
	// gives root a PrefabInstance{name}. False with a message in error if the name is not valid, the tree refers to
	// entities outside it, or the file can't be written; root is left alone then.
	bool SavePrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                const std::filesystem::path& folder, const std::string& name, std::string& error);

	// Creates a copy of the prefab at the top level of the scene and returns its root, which has a PrefabInstance.
	// Null with a message in error if the file is missing or does not load; nothing is kept then.
	[[nodiscard]] ecs::Entity InstantiatePrefab(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                            const std::filesystem::path& folder, const std::string& name,
	                                            std::string& error);

	// The prefab that root is an instance of: its PrefabInstance name, or empty if it has none.
	[[nodiscard]] std::string PrefabNameOf(const ecs::Registry& registry, ecs::Entity root);

	// Where the kept version of prefab `name` with this hash is (see PrefabInstance::base).
	[[nodiscard]] std::filesystem::path PrefabVersionFile(const std::filesystem::path& folder, const std::string& name,
	                                                      const std::string& hash);

	// What ApplyToPrefab did to the other copies of the prefab in the registry.
	struct ApplyReport
	{
		int updated = 0;          // copies brought up to date with the new prefab
		int skipped = 0;          // copies that could not be (made before the prefab had part numbers, or unreadable)
		int partial = 0;          // copies a component failed to load in, after other changes were made to them
		int keptEdited = 0;       // entities the prefab dropped that a copy had edited, so they were kept
		std::string firstProblem; // why the first skipped copy was skipped
		std::string firstPartialProblem; // what failed in the first partly updated copy
	};

	// Saves the tree under root over the prefab it is an instance of, then updates every other copy of that prefab in
	// the registry the way SyncCopyToPrefab does, so each keeps its own tweaks. False (with error) if root is not an
	// instance or the prefab can't be saved; report, if given, says what happened to the other copies.
	bool ApplyToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                   const std::filesystem::path& folder, std::string& error, ApplyReport* report = nullptr);

	// Brings every copy in the registry that is behind its prefab file up to date (the copy remembers the version it
	// was last updated to, and the editor keeps old versions in `<prefabs>/.history`). Copies on the current
	// version are left alone; copies whose version is not known or kept are skipped, and counted in report.
	void UpdateStaleCopies(ecs::Registry& registry, const ecs::TypeRegistry& types, const std::filesystem::path& folder,
	                       ApplyReport& report);

	// What updating the copies in one scene file did, or would do.
	struct SceneFileUpdate
	{
		std::string file;        // the scene's file name
		int updated = 0;         // copies brought up to date
		int skipped = 0;         // copies that could not be
		int partial = 0;         // copies a component failed to load in
		std::string problem;     // the scene could not be read or written, or the first reason a copy was skipped
		bool saveFailed = false; // the updated scene could not be written
	};

	// The scene files in scenesFolder (except exceptScene) that have copies behind their prefab, with what updating
	// them does. With write false nothing is changed on disk (a preview); with write true each scene that gained an
	// update is saved again (settings kept). Files with nothing to update are not listed.
	[[nodiscard]] std::vector<SceneFileUpdate> UpdateCopiesInSceneFiles(const ecs::TypeRegistry& types,
	                                                                    const std::filesystem::path& scenesFolder,
	                                                                    const std::filesystem::path& prefabsFolder,
	                                                                    const std::string& exceptScene, bool write);

	// Replaces the tree under root with a fresh copy of its prefab, keeping where the root is (its parent and its
	// position; its other fields come from the prefab). Returns the new root; Null
	// with a message in error if root is not an instance or the prefab can't be loaded, and then nothing changes.
	[[nodiscard]] ecs::Entity RevertToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                                         const std::filesystem::path& folder, std::string& error);
} // namespace engine::editor
