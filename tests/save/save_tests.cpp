#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "core/log.hpp"
#include "core/text.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/typeregistry.hpp"
#include "save/save.hpp"

namespace
{
	using namespace engine;
	using core::JsonValue;
	using save::LoadStatus;
	using save::SaveDocument;

	struct TempFolder
	{
		std::filesystem::path path;

		explicit TempFolder(const std::string& name)
		    : path(std::filesystem::temp_directory_path() / ("ecs_engine_save_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}
		~TempFolder() { std::filesystem::remove_all(path); }
		TempFolder(const TempFolder&) = delete;
		TempFolder& operator=(const TempFolder&) = delete;
	};

	void Write(const std::filesystem::path& file, const std::string& text)
	{
		std::ofstream(file, std::ios::binary) << text;
	}

	[[nodiscard]] SaveDocument Document(int version, int gold)
	{
		SaveDocument document;
		document.version = version;
		document.meta.Set("name", "Ada");
		document.data.Set("gold", gold);
		return document;
	}

	[[nodiscard]] int Gold(const SaveDocument& document)
	{
		const JsonValue* gold = document.data.Find("gold");
		return gold != nullptr && gold->AsInt() ? static_cast<int>(*gold->AsInt()) : -1;
	}

	// Remembers what is logged during one test, and nothing afterwards, even if a check throws.
	struct LogMemory
	{
		LogMemory()
		{
			core::SetLogHistoryCapacity(8);
			core::ClearLogHistory();
		}
		~LogMemory() { core::SetLogHistoryCapacity(0); }
		LogMemory(const LogMemory&) = delete;
		LogMemory& operator=(const LogMemory&) = delete;
	};
} // namespace

TEST_CASE("A save round-trips its version, meta and data", "[save]")
{
	const TempFolder folder("roundtrip");
	const auto file = folder.path / "a" / "game.json"; // the folder is made
	REQUIRE(save::WriteSave(file, Document(2, 150)));

	const save::LoadedSave loaded = save::LoadSave(file, 2);
	REQUIRE(loaded.Ok());
	CHECK_FALSE(loaded.migrated);
	CHECK_FALSE(loaded.usedBackup);
	CHECK(loaded.document.version == 2);
	CHECK(Gold(loaded.document) == 150);
	CHECK(loaded.document.meta.Find("name")->AsString() == "Ada");
	CHECK_FALSE(loaded.document.entities.has_value());
}

TEST_CASE("A missing save is Missing, not an error", "[save]")
{
	const TempFolder folder("missing");
	const save::LoadedSave loaded = save::LoadSave(folder.path / "none.json", 1);
	CHECK(loaded.status == LoadStatus::Missing);
	CHECK_FALSE(loaded.Ok());
}

TEST_CASE("Old saves are upgraded step by step", "[save][migrate]")
{
	const TempFolder folder("migrate");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(1, 10)));

	save::Migrations migrations;
	migrations.Add(1, [](SaveDocument& document, std::string&)
	{
		document.data.Set("silver", 5); // version 2 added silver
		return true;
	});
	migrations.Add(2, [](SaveDocument& document, std::string&)
	{
		document.data.Set("gold", *document.data.Find("gold")->AsInt() * 100); // version 3 counts in coins
		return true;
	});

	const save::LoadedSave loaded = save::LoadSave(file, 3, migrations);
	REQUIRE(loaded.Ok());
	CHECK(loaded.migrated);
	CHECK(loaded.document.version == 3);
	CHECK(Gold(loaded.document) == 1000);
	CHECK(loaded.document.data.Find("silver")->AsInt() == 5);
}

TEST_CASE("A missing or failing migration is a Failed load", "[save][migrate]")
{
	const TempFolder folder("badmigrate");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(1, 10)));

	const save::LoadedSave none = save::LoadSave(file, 2);
	CHECK(none.status == LoadStatus::Failed);
	CHECK(none.message.find("version 1") != std::string::npos);

	save::Migrations failing;
	failing.Add(1, [](SaveDocument&, std::string& error)
	{
		error = "gold is missing";
		return false;
	});
	const save::LoadedSave loaded = save::LoadSave(file, 2, failing);
	CHECK(loaded.status == LoadStatus::Failed);
	CHECK(loaded.message == "gold is missing");
}

TEST_CASE("A save from a newer game is refused and left alone", "[save]")
{
	const TempFolder folder("toonew");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(5, 10)));
	const save::LoadedSave loaded = save::LoadSave(file, 3);
	CHECK(loaded.status == LoadStatus::TooNew);
	CHECK(loaded.message.find("newer") != std::string::npos);
	CHECK(save::LoadSave(file, 5).Ok()); // still there, readable by the version that wrote it

	// Saving over it is refused too, and its backup is not replaced.
	CHECK_FALSE(save::WriteSave(file, Document(3, 1)));
	CHECK(save::LoadSave(file, 5).Ok());
	CHECK(save::LoadSave(file, 5).document.version == 5);
	CHECK(save::WriteSave(file, Document(5, 11))); // the same or a newer game may save
}

TEST_CASE("Warnings about a save name its path in UTF-8, whatever characters are in it", "[save]")
{
	// Polish and Japanese together: no older Windows code page has both, so path::string() would throw.
	const TempFolder folder("unicode");
	const auto file = folder.path / u8"Micha\u0142 \u65E5\u672C" / "game.json";
	const LogMemory memory;

	REQUIRE(save::WriteSave(file, Document(5, 10)));
	CHECK_FALSE(save::WriteSave(file, Document(3, 1)));
	std::vector<core::LogRecord> logged = core::LogHistory();
	REQUIRE(logged.size() == 1);
	CHECK(logged[0].message.starts_with("not overwriting " + core::PathText(file) + ": "));

	// A folder where the backup goes: the backup fails, the save itself does not.
	std::filesystem::path backup = file;
	backup += ".bak";
	std::filesystem::create_directory(backup);
	core::ClearLogHistory();
	CHECK(save::WriteSave(file, Document(5, 11)));
	logged = core::LogHistory();
	REQUIRE(logged.size() == 1);
	CHECK(logged[0].message.starts_with("could not back up " + core::PathText(file) + ": "));
	CHECK(Gold(save::LoadSave(file, 5).document) == 11);
}

TEST_CASE("Writing keeps the previous good save as a backup", "[save][backup]")
{
	const TempFolder folder("backup");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(1, 100)));
	REQUIRE(save::WriteSave(file, Document(1, 200)));
	CHECK(Gold(save::LoadSave(file, 1).document) == 200);

	std::filesystem::path backup = file;
	backup += ".bak";
	REQUIRE(std::filesystem::exists(backup));
	CHECK(Gold(save::LoadSave(backup, 1).document) == 100);
}

TEST_CASE("A corrupt save falls back to the backup", "[save][backup]")
{
	const TempFolder folder("fallback");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(1, 100)));
	REQUIRE(save::WriteSave(file, Document(1, 200)));
	Write(file, "{ this is not json");

	const save::LoadedSave loaded = save::LoadSave(file, 1);
	REQUIRE(loaded.Ok());
	CHECK(loaded.usedBackup);
	CHECK(Gold(loaded.document) == 100);

	// A bad main file is never copied over the good backup by the next save.
	REQUIRE(save::WriteSave(file, Document(1, 300)));
	CHECK(Gold(save::LoadSave(file, 1).document) == 300);
	std::filesystem::path backup = file;
	backup += ".bak";
	CHECK(Gold(save::LoadSave(backup, 1).document) == 100);
}

TEST_CASE("A save and its backup both unreadable is Corrupt", "[save][backup]")
{
	const TempFolder folder("corrupt");
	const auto file = folder.path / "game.json";
	Write(file, "garbage");
	std::filesystem::path backup = file;
	backup += ".bak";
	Write(backup, "more garbage");
	CHECK(save::LoadSave(file, 1).status == LoadStatus::Corrupt);

	Write(file, R"({"format": 99, "version": 1})"); // valid JSON, wrong format
	CHECK(save::LoadSave(file, 1).status == LoadStatus::Corrupt);
	Write(file, R"({"format": 1, "version": 0})");
	std::filesystem::remove(backup);
	CHECK(save::LoadSave(file, 1).status == LoadStatus::Corrupt);
	Write(file, "[1, 2]");
	CHECK(save::LoadSave(file, 1).status == LoadStatus::Corrupt);
}

TEST_CASE("Slots list what is saved for a load screen, and delete cleanly", "[save][slots]")
{
	const TempFolder folder("slots");
	REQUIRE(save::WriteSave(save::SlotPath(folder.path, 2), Document(4, 7)));
	Write(save::SlotPath(folder.path, 3), "broken");

	const auto slots = save::ListSlots(folder.path, 3);
	REQUIRE(slots.size() == 3);
	CHECK(slots[0].status == LoadStatus::Missing);
	CHECK(slots[1].status == LoadStatus::Ok);
	CHECK(slots[1].slot == 2);
	CHECK(slots[1].version == 4);
	CHECK(slots[1].meta.Find("name")->AsString() == "Ada");
	CHECK(slots[2].status == LoadStatus::Corrupt);

	// Only a damaged backup left: Corrupt here too, as LoadSave says, so a new game does not silently take the slot.
	Write(save::SlotPath(folder.path, 1).string() + ".bak", "broken");
	CHECK(save::ListSlots(folder.path, 3)[0].status == LoadStatus::Corrupt);
	CHECK(save::LoadSave(save::SlotPath(folder.path, 1), 1).status == LoadStatus::Corrupt);
	std::filesystem::remove(save::SlotPath(folder.path, 1).string() + ".bak");

	REQUIRE(save::WriteSave(save::SlotPath(folder.path, 2), Document(4, 8))); // makes a backup too
	CHECK(save::DeleteSlot(folder.path, 2));
	CHECK(save::ListSlots(folder.path, 3)[1].status == LoadStatus::Missing);
	CHECK(save::DeleteSlot(folder.path, 1)); // nothing there: fine
}

TEST_CASE("Entities are saved with the game and come back with their references", "[save][entities]")
{
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);

	ecs::Registry registry;
	const ecs::Entity leader = registry.Create();
	registry.Add<ecs::Name>(leader, ecs::Name{"Ada"});
	const ecs::Entity pet = registry.Create();
	registry.Add<ecs::Name>(pet, ecs::Name{"Rex"});
	registry.Add<ecs::Parent>(pet, ecs::Parent{leader});
	const ecs::Entity other = registry.Create(); // not saved
	registry.Add<ecs::Name>(other, ecs::Name{"Tree"});

	const TempFolder folder("entities");
	const auto file = folder.path / "game.json";
	SaveDocument document = Document(1, 1);
	ecs::Issues issues;
	const std::vector<ecs::Entity> party{leader, pet};
	document.entities = save::SaveEntities(registry, types, party, issues);
	REQUIRE(issues.Ok());
	REQUIRE(save::WriteSave(file, document));

	const save::LoadedSave loaded = save::LoadSave(file, 1);
	REQUIRE(loaded.Ok());
	REQUIRE(loaded.document.entities.has_value());

	ecs::Registry fresh;
	const ecs::SceneLoadResult result = save::LoadEntities(fresh, types, loaded.document);
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 2);
	CHECK(fresh.GetComponent<ecs::Name>(result.entities[0]).value == "Ada");
	CHECK(fresh.GetComponent<ecs::Parent>(result.entities[1]).entity == result.entities[0]);

	// A save with no entities loads none, without complaint.
	SaveDocument plain = Document(1, 1);
	CHECK(save::LoadEntities(fresh, types, plain).entities.empty());
}

TEST_CASE("A huge version number in a file is rejected rather than trusted", "[save]")
{
	const TempFolder folder("hugeversion");
	const auto file = folder.path / "game.json";
	Write(file, R"({"format": 1, "version": 99999999999})");
	CHECK(save::LoadSave(file, 1).status == LoadStatus::Corrupt);
}

TEST_CASE("An older game does not overwrite a newer save that only survives as the backup", "[save][backup]")
{
	const TempFolder folder("toonewbackup");
	const auto file = folder.path / "game.json";
	REQUIRE(save::WriteSave(file, Document(5, 10)));
	REQUIRE(save::WriteSave(file, Document(5, 11))); // now there is a backup too
	Write(file, "damaged");
	CHECK_FALSE(save::WriteSave(file, Document(3, 1)));
	CHECK(save::LoadSave(file, 5).document.version == 5); // the backup is still the newer game's save
}

TEST_CASE("Slots say when they were restored from the backup", "[save][slots]")
{
	const TempFolder folder("slotbackup");
	const auto file = save::SlotPath(folder.path, 1);
	REQUIRE(save::WriteSave(file, Document(4, 7)));
	REQUIRE(save::WriteSave(file, Document(4, 8)));
	CHECK_FALSE(save::ListSlots(folder.path, 1)[0].usedBackup);
	Write(file, "damaged");
	const auto slots = save::ListSlots(folder.path, 1);
	CHECK(slots[0].status == LoadStatus::Ok);
	CHECK(slots[0].usedBackup);
	CHECK(slots[0].version == 4);
}
