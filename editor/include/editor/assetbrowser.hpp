#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "editor/assetcatalog.hpp"
#include "editor/assetthumbnails.hpp"
#include "editor/editor.hpp"

namespace engine::editor
{
	// What the Assets panel needs from the editor for Find references and Rename. All optional: without `types`
	// only prefabs can be searched and renamed.
	struct AssetBrowserHooks
	{
		// The component types of the scene being edited (to know which fields name an asset).
		std::function<const ecs::TypeRegistry*()> types;
		// Why a rename must wait ("save the scene first", "stop Play first"), or empty when it can go ahead. A rename
		// rewrites the scene files on disk, so the open scene must have no unsaved changes.
		std::function<std::string()> renameBlocker;
		// Called after the files changed: the editor reloads the open scene so a later save cannot undo the rename.
		std::function<void()> afterRename;
		// Opens a scene file of the scene folder (a click on a reference); false if it could not.
		std::function<bool(const std::string&)> openScene;
	};

	// Adds the Assets panel: the sprites, fonts and sounds found under assetsFolder (see AssetCatalog), a tab
	// each, with a search box, a Rescan button and Copy name. Give the returned catalog to PanelState::assets so
	// the Inspector's pick-lists show the same assets. The panel starts closed.
	// The Sprites tab can show a grid of pictures and, for the selected sprite, a preview and its import settings
	// (the numbers on its manifest line, which Apply writes back). The pictures need `thumbnails`, whose renderer the
	// game sets (EditorGame does); without it the preview shows the settings only.
	// With a sceneFolder, a Scenes tab lists its .json files. Every row (a sprite, font, sound or scene) can be
	// dragged: onto the Viewport (a sprite makes an entity, a scene opens) or an Inspector field that takes that kind
	// of asset.
	// Above the tabs, the selected sprite, font, sound or prefab has **Find references** (every scene and prefab
	// field that names it; a click opens the scene) and, except for a font, **Rename...**, which renames the asset
	// itself (a manifest line, a sound file or a prefab file) and every name in the scene and prefab files that
	// uses it. Names written in C++ are not found or changed.
	std::shared_ptr<AssetCatalog> AddAssetBrowser(Editor& editor, std::filesystem::path assetsFolder,
	                                              std::shared_ptr<AssetThumbnails> thumbnails = nullptr,
	                                              std::filesystem::path sceneFolder = {},
	                                              AssetBrowserHooks hooks = {});

	// True if the entry's name contains needle, ignoring case; an empty needle matches everything (the panel's search).
	[[nodiscard]] bool AssetMatches(const AssetEntry& entry, const std::string& needle);
} // namespace engine::editor
