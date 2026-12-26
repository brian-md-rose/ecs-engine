#include "save/save.hpp"

#include <system_error>
#include <utility>

#include "core/files.hpp"
#include "core/log.hpp"
#include "core/text.hpp"

namespace engine::save
{
	namespace
	{
		[[nodiscard]] std::filesystem::path BackupPath(const std::filesystem::path& file)
		{
			std::filesystem::path backup = file;
			backup += ".bak";
			return backup;
		}

		core::JsonValue ToJson(const SaveDocument& document)
		{
			core::JsonValue root = core::JsonValue::Object();
			root.Set("format", kSaveFormat);
			root.Set("version", document.version);
			root.Set("meta", document.meta);
			root.Set("data", document.data);
			if (document.entities) root.Set("entities", *document.entities);
			return root;
		}

		struct Parsed
		{
			LoadStatus status = LoadStatus::Ok;
			std::string message;
			SaveDocument document;
		};

		[[nodiscard]] Parsed ReadDocument(const std::filesystem::path& file)
		{
			Parsed parsed;
			std::error_code error;
			if (!std::filesystem::exists(file, error))
			{
				parsed.status = LoadStatus::Missing;
				parsed.message = "no save file";
				return parsed;
			}
			core::JsonResult json = core::LoadJson(file);
			if (!json.value)
			{
				parsed.status = LoadStatus::Corrupt;
				parsed.message = json.error.message;
				return parsed;
			}
			const core::JsonValue& root = *json.value;
			const core::JsonValue* format = root.Find("format");
			const core::JsonValue* version = root.Find("version");
			if (!root.IsObject() || format == nullptr || format->AsInt() != kSaveFormat || version == nullptr ||
			    !version->AsInt() || *version->AsInt() < 1 || *version->AsInt() > 1'000'000)
			{
				parsed.status = LoadStatus::Corrupt;
				parsed.message = "not a save file of this format";
				return parsed;
			}
			parsed.document.version = static_cast<int>(*version->AsInt());
			if (const core::JsonValue* meta = root.Find("meta"); meta != nullptr && meta->IsObject())
				parsed.document.meta = *meta;
			if (const core::JsonValue* data = root.Find("data"); data != nullptr)
				parsed.document.data = *data;
			if (const core::JsonValue* entities = root.Find("entities"); entities != nullptr && entities->IsObject())
				parsed.document.entities = *entities;
			return parsed;
		}

		// Reads file, or its ".bak" if the file is missing or bad. A missing file with only a damaged backup is Corrupt, not Missing, so a slot picker and a loader agree.
		[[nodiscard]] Parsed ReadWithFallback(const std::filesystem::path& file, bool& usedBackup)
		{
			usedBackup = false;
			Parsed parsed = ReadDocument(file);
			if (parsed.status == LoadStatus::Ok) return parsed;
			Parsed backup = ReadDocument(BackupPath(file));
			if (backup.status == LoadStatus::Ok)
			{
				usedBackup = true;
				return backup;
			}
			if (parsed.status == LoadStatus::Missing && backup.status != LoadStatus::Missing)
			{
				parsed.status = LoadStatus::Corrupt; // only a damaged backup is left
				parsed.message = "the backup save is unreadable: " + backup.message;
			}
			return parsed;
		}
	} // namespace

	void Migrations::Add(int from, Step step)
	{
		steps[from] = std::move(step);
	}

	bool Migrations::Upgrade(SaveDocument& document, int target, std::string& error) const
	{
		while (document.version < target)
		{
			const auto step = steps.find(document.version);
			if (step == steps.end())
			{
				error = "no migration from save version " + std::to_string(document.version);
				return false;
			}
			if (!step->second(document, error))
			{
				if (error.empty()) error = "migration from save version " + std::to_string(document.version) + " failed";
				return false;
			}
			++document.version;
		}
		return true;
	}

	bool WriteSave(const std::filesystem::path& file, const SaveDocument& document)
	{
		const Parsed existing = ReadDocument(file);
		// A save from a newer game is never overwritten, or a downgrade would destroy it, whether it is in the file or
		// only in the backup behind a damaged file. DeleteSlot clears one on purpose.
		bool fromBackup = false;
		const Parsed readable = existing.status == LoadStatus::Ok ? existing : ReadWithFallback(file, fromBackup);
		if (readable.status == LoadStatus::Ok && readable.document.version > document.version)
		{
			core::LogWarning("not overwriting " + core::PathText(file) +
			                 ": it was saved by a newer version of the game (save version " +
			                 std::to_string(readable.document.version) + ", this game writes " +
			                 std::to_string(document.version) + ")");
			return false;
		}
		// Keep the last good save as the backup, but never replace it with a file that is itself bad.
		if (existing.status == LoadStatus::Ok)
		{
			std::error_code error;
			std::filesystem::copy_file(file, BackupPath(file), std::filesystem::copy_options::overwrite_existing, error);
			if (error) core::LogWarning("could not back up " + core::PathText(file) + ": " + error.message());
		}
		return core::WriteJson(file, ToJson(document));
	}

	LoadedSave LoadSave(const std::filesystem::path& file, int currentVersion, const Migrations& migrations)
	{
		LoadedSave loaded;
		bool usedBackup = false;
		Parsed parsed = ReadWithFallback(file, usedBackup);
		loaded.usedBackup = usedBackup;
		if (parsed.status != LoadStatus::Ok)
		{
			loaded.status = parsed.status;
			loaded.message = std::move(parsed.message);
			return loaded;
		}

		loaded.document = std::move(parsed.document);
		if (loaded.document.version > currentVersion)
		{
			loaded.status = LoadStatus::TooNew;
			loaded.message = "saved by a newer version of the game (save version " +
			                 std::to_string(loaded.document.version) + ", this game reads up to " +
			                 std::to_string(currentVersion) + ")";
			return loaded;
		}
		if (loaded.document.version < currentVersion)
		{
			std::string error;
			if (!migrations.Upgrade(loaded.document, currentVersion, error))
			{
				loaded.status = LoadStatus::Failed;
				loaded.message = std::move(error);
				return loaded;
			}
			loaded.migrated = true;
		}
		loaded.status = LoadStatus::Ok;
		return loaded;
	}

	std::filesystem::path SlotPath(const std::filesystem::path& folder, int slot)
	{
		return folder / ("slot-" + std::to_string(slot) + ".json");
	}

	std::vector<SlotInfo> ListSlots(const std::filesystem::path& folder, int count)
	{
		std::vector<SlotInfo> slots;
		for (int slot = 1; slot <= count; ++slot)
		{
			SlotInfo info{.slot = slot};
			bool usedBackup = false;
			Parsed parsed = ReadWithFallback(SlotPath(folder, slot), usedBackup);
			info.status = parsed.status;
			info.usedBackup = usedBackup;
			if (parsed.status == LoadStatus::Ok)
			{
				info.meta = std::move(parsed.document.meta);
				info.version = parsed.document.version;
			}
			slots.push_back(std::move(info));
		}
		return slots;
	}

	bool DeleteSlot(const std::filesystem::path& folder, int slot)
	{
		const std::filesystem::path file = SlotPath(folder, slot);
		std::error_code error;
		std::filesystem::remove(file, error);
		const bool mainGone = !std::filesystem::exists(file, error);
		std::filesystem::remove(BackupPath(file), error);
		return mainGone && !std::filesystem::exists(BackupPath(file), error);
	}

	core::JsonValue SaveEntities(const ecs::Registry& registry, const ecs::TypeRegistry& types,
	                             std::span<const ecs::Entity> entities, ecs::Issues& issues)
	{
		return ecs::SaveScene(registry, types, issues, entities);
	}

	ecs::SceneLoadResult LoadEntities(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                  const SaveDocument& document)
	{
		if (!document.entities) return {};
		return ecs::LoadScene(registry, types, *document.entities);
	}
} // namespace engine::save
