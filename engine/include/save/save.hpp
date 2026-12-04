#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "ecs/entity.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/typeregistry.hpp"

// Structured, safe game saves: a versioned JSON file with save slots, written atomically with a backup of the
// last good save, upgraded by migrations when the game's data changes, and able to hold registered entities (a
// party, an inventory) without hand-written encoders. `core::SaveData` stays for flat settings. See docs/saves.md.
//
//     {
//       "format": 1,                 // this file layout, kSaveFormat
//       "version": 3,                // the game's own data version
//       "meta": { "name": "Ada", "playtime": 5231 },   // what a slot picker shows; optional
//       "data": { ... },             // the game's JSON; optional
//       "entities": { ... }          // a scene (ecs/scene.hpp) of the saved entities; optional
//     }
namespace engine::save
{
	inline constexpr int kSaveFormat = 1;

	struct SaveDocument
	{
		int version = 1; // the game's data version this was written with
		core::JsonValue meta = core::JsonValue::Object();
		core::JsonValue data = core::JsonValue::Object();
		std::optional<core::JsonValue> entities; // a scene made by SaveEntities
	};

	// Upgrades old saves one version at a time. Add(from, step) registers the step that turns a document of
	// version `from` into one of version from + 1; it changes the document in place (rename a field, add a new
	// one with a default) and returns false with a message in `error` if it cannot.
	class Migrations
	{
	public:
		using Step = std::function<bool(SaveDocument& document, std::string& error)>;

		void Add(int from, Step step);

		// Runs the steps from document.version up to `target`, setting document.version after each. False, with
		// the reason, if a step is missing or fails (the document is then left part way).
		[[nodiscard]] bool Upgrade(SaveDocument& document, int target, std::string& error) const;

	private:
		std::map<int, Step> steps;
	};

	enum class LoadStatus
	{
		Ok,
		Missing, // no such file (and no backup)
		Corrupt, // it, and its backup, could not be read as a save
		TooNew,  // written by a newer version of the game; left alone so a downgrade does not destroy it
		Failed   // a migration step failed
	};

	struct LoadedSave
	{
		LoadStatus status = LoadStatus::Missing;
		std::string message; // why, when not Ok
		SaveDocument document;
		bool migrated = false;    // the file was older and has been upgraded in memory (save to keep it)
		bool usedBackup = false;  // the main file was unreadable, so the previous save was loaded instead

		[[nodiscard]] bool Ok() const noexcept { return status == LoadStatus::Ok; }
	};

	// Writes document to file atomically (a crash leaves the old file whole). If the file already holds a valid
	// save it is first copied to file + ".bak", so one bad write or one bad save cannot lose everything. The
	// folder is made if needed. False if anything failed; the reason is logged. A file already holding a save with a higher
	// version than document is left alone and false is returned, so an older game cannot destroy a newer game's save
	// (DeleteSlot removes one on purpose).
	bool WriteSave(const std::filesystem::path& file, const SaveDocument& document);

	// Reads a save, upgrading it with migrations to currentVersion. If the file is missing or corrupt, the
	// ".bak" copy is tried (usedBackup). A save newer than currentVersion is TooNew and not touched.
	[[nodiscard]] LoadedSave LoadSave(const std::filesystem::path& file, int currentVersion,
	                                  const Migrations& migrations = {});

	// Slots: files named slot-1.json, slot-2.json ... in a folder.
	[[nodiscard]] std::filesystem::path SlotPath(const std::filesystem::path& folder, int slot);

	struct SlotInfo
	{
		int slot = 0;
		LoadStatus status = LoadStatus::Missing;
		core::JsonValue meta = core::JsonValue::Object(); // for the slot picker; empty unless Ok
		int version = 0;
		bool usedBackup = false; // the main file was bad, so meta and version come from the previous save
	};

	// The state of slots 1 to count, for a "load game" screen: Missing slots are empty. Does not migrate; meta is
	// read as written. Compare version with your own to grey out a slot a newer game wrote (LoadSave says TooNew).
	[[nodiscard]] std::vector<SlotInfo> ListSlots(const std::filesystem::path& folder, int count);

	// Removes the slot's save and its backup. True if there is nothing left afterwards.
	bool DeleteSlot(const std::filesystem::path& folder, int slot);

	// Saves the listed entities (their registered components, and the references among them) as a scene, for
	// SaveDocument::entities. Anything wrong is reported in issues, as for ecs::SaveScene.
	[[nodiscard]] core::JsonValue SaveEntities(const ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                           std::span<const ecs::Entity> entities, ecs::Issues& issues);

	// Creates the saved entities again (ecs::LoadScene): all or none.
	[[nodiscard]] ecs::SceneLoadResult LoadEntities(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                                const SaveDocument& document);
} // namespace engine::save
