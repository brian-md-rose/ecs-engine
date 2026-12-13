#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "ecs/typeregistry.hpp"

namespace engine::editor
{
	// Where a scene or prefab file names an asset: Find references lists these, Rename rewrites them.
	struct AssetReference
	{
		std::filesystem::path file; // the scene or prefab file
		std::string entity;         // the entity's name in the file, or "#<id>" when it has none
		std::string component;
		std::string field;
	};

	// What a rename did. error is empty when it worked.
	struct RenameOutcome
	{
		std::size_t filesChanged = 0;
		std::size_t replaced = 0;
		std::size_t skipped = 0; // files that could not be read (a parse error), so any name in them was not changed
		std::string error;
	};

	// The `.json` files directly inside each folder, sorted by path (the scenes and the prefabs to search).
	[[nodiscard]] std::vector<std::filesystem::path> ListJsonFiles(const std::vector<std::filesystem::path>& folders);

	// Every String field marked FieldHints::assetKind == kind, in every component the registry knows, whose value is
	// name. A Sprite's `source` rectangle is not a name and is not listed. Files that cannot be read are skipped.
	[[nodiscard]] std::vector<AssetReference> FindAssetReferences(const ecs::TypeRegistry& types,
	                                                              const std::vector<std::filesystem::path>& files,
	                                                              ecs::AssetKind kind, const std::string& name);

	// Every `PrefabInstance` whose name is the prefab's.
	[[nodiscard]] std::vector<AssetReference> FindPrefabReferences(const std::vector<std::filesystem::path>& files,
	                                                               const std::string& name);

	// The same fields, with oldName replaced by newName and the files written back (only those that had one).
	// Stops at the first file it cannot write and says so in error; files already written stay changed.
	[[nodiscard]] RenameOutcome RenameAssetReferences(const ecs::TypeRegistry& types,
	                                                  const std::vector<std::filesystem::path>& files,
	                                                  ecs::AssetKind kind, const std::string& oldName,
	                                                  const std::string& newName);
	[[nodiscard]] RenameOutcome RenamePrefabReferences(const std::vector<std::filesystem::path>& files,
	                                                   const std::string& oldName, const std::string& newName);

	// Renames the thing itself, before the references are rewritten, and says why not (an empty string means done).
	//  - A sprite: the name on its `sprite` or `region` line of the manifest; the new name must be one word and not
	//    in use. The PNG keeps its file name.
	//  - A sound: its file, inside the same folder, keeping the extension. newName is the new path inside the assets
	//    folder (music/theme2.ogg).
	//  - A prefab: its file in the prefabs folder.
	[[nodiscard]] std::string RenameSpriteSource(const std::filesystem::path& manifest, std::size_t line,
	                                             const std::string& oldName, const std::string& newName);
	[[nodiscard]] std::string RenameSoundFile(const std::filesystem::path& assetsFolder, const std::string& oldName,
	                                          const std::string& newName);
	[[nodiscard]] std::string RenamePrefabFile(const std::filesystem::path& prefabFolder, const std::string& oldName,
	                                           const std::string& newName);
} // namespace engine::editor
