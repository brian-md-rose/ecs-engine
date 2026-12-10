#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "core/json.hpp"
#include "core/text.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/typeregistry.hpp"
#include "editor/assetrefs.hpp"
#include "graphics/image.hpp"
#include "graphics/imagefile.hpp"

using engine::ecs::AssetKind;
using namespace engine::editor;

namespace
{
	struct Voice
	{
		std::string clip;
		std::string note;
	};

	engine::ecs::TypeRegistry MakeTypes()
	{
		engine::ecs::TypeRegistry types;
		engine::ecs::RegisterEngineComponents(types);
		types.Register<Voice>("Voice")
		    .Field("clip", &Voice::clip, {.assetKind = AssetKind::Sound})
		    .Field("note", &Voice::note);
		return types;
	}

	std::filesystem::path FreshFolder(const std::string& name)
	{
		const auto folder = std::filesystem::temp_directory_path() / "ecs_engine_assetrefs" / name;
		std::error_code ignored;
		std::filesystem::remove_all(folder, ignored);
		std::filesystem::create_directories(folder / "scenes");
		std::filesystem::create_directories(folder / "prefabs");
		std::filesystem::create_directories(folder / "music");
		return folder;
	}

	void Write(const std::filesystem::path& file, const std::string& text)
	{
		std::ofstream(file, std::ios::binary) << text;
	}

	const char* kScene = R"({"format":1,"entities":[
	  {"id":1,"name":"Radio","components":{"Voice":{"clip":"music/old.ogg","note":"music/old.ogg"}}},
	  {"id":2,"components":{"Voice":{"clip":"music/other.ogg"},"PrefabInstance":{"name":"npc"}}}]})";
} // namespace

TEST_CASE("Find references lists the fields marked with the asset kind, not other strings", "[editor][assets]")
{
	const auto folder = FreshFolder("find");
	Write(folder / "scenes" / "a.json", kScene);
	Write(folder / "scenes" / "broken.json", "{ not json");
	const auto files = ListJsonFiles({folder / "scenes", folder / "prefabs"});
	REQUIRE(files.size() == 2);

	const auto types = MakeTypes();
	const auto found = FindAssetReferences(types, files, AssetKind::Sound, "music/old.ogg");
	REQUIRE(found.size() == 1);
	CHECK(found[0].entity == "Radio");
	CHECK(found[0].component == "Voice");
	CHECK(found[0].field == "clip"); // `note` holds the same text but is not an asset field
	CHECK(FindAssetReferences(types, files, AssetKind::Sound, "nothing.ogg").empty());

	const auto prefabs = FindPrefabReferences(files, "npc");
	REQUIRE(prefabs.size() == 1);
	CHECK(prefabs[0].entity == "#2"); // no name: the id
}

TEST_CASE("Renaming rewrites only the matching asset fields", "[editor][assets]")
{
	const auto folder = FreshFolder("rename");
	Write(folder / "scenes" / "a.json", kScene);
	Write(folder / "scenes" / "b.json", R"({"format":1,"entities":[]})");
	const auto files = ListJsonFiles({folder / "scenes"});
	const auto types = MakeTypes();

	const RenameOutcome outcome =
	    RenameAssetReferences(types, files, AssetKind::Sound, "music/old.ogg", "music/new.ogg");
	CHECK(outcome.error.empty());
	CHECK(outcome.filesChanged == 1);
	CHECK(outcome.replaced == 1);
	CHECK(FindAssetReferences(types, files, AssetKind::Sound, "music/old.ogg").empty());
	CHECK(FindAssetReferences(types, files, AssetKind::Sound, "music/new.ogg").size() == 1);

	// The note field, with the same old text, was left alone.
	const auto reread = engine::core::LoadJson(folder / "scenes" / "a.json");
	REQUIRE(reread.value);
	const engine::core::JsonValue& entities = *reread.value->Find("entities");
	const engine::core::JsonValue& first = entities[0];
	const engine::core::JsonValue& voice = *first.Find("components")->Find("Voice");
	CHECK(*voice.Find("note")->AsString() == "music/old.ogg");
	CHECK(*voice.Find("clip")->AsString() == "music/new.ogg");

	// A scene that does not parse is counted, not silently passed over.
	Write(folder / "scenes" / "broken.json", "{ not json");
	const auto withBroken = ListJsonFiles({folder / "scenes"});
	CHECK(RenameAssetReferences(types, withBroken, AssetKind::Sound, "music/new.ogg", "music/n2.ogg").skipped == 1);
	std::filesystem::remove(folder / "scenes" / "broken.json");

	const RenameOutcome prefab = RenamePrefabReferences(files, "npc", "villager");
	CHECK(prefab.replaced == 1);
	CHECK(FindPrefabReferences(files, "villager").size() == 1);
}

TEST_CASE("Renaming a sprite changes only its name on the manifest line", "[editor][assets]")
{
	const auto folder = FreshFolder("sprite");
	REQUIRE(engine::graphics::SaveImage(engine::graphics::Image(16, 8), folder / "sheet.png"));
	Write(folder / "sprites.sheet", "# sprites\nimage sheet.png\nregion hero 0 0 8 8 2\nregion rock 8 0 8 8\n");
	const auto manifest = folder / "sprites.sheet";

	CHECK_FALSE(RenameSpriteSource(manifest, 3, "hero", "bad name").empty());
	CHECK_FALSE(RenameSpriteSource(manifest, 4, "hero", "x").empty()); // line 4 is not hero
	CHECK(RenameSpriteSource(manifest, 3, "hero", "knight").empty());
	const auto text = engine::core::ReadTextFile(manifest);
	REQUIRE(text);
	CHECK(*text == "# sprites\nimage sheet.png\nregion knight 0 0 8 8 2\nregion rock 8 0 8 8\n");
	CHECK_FALSE(RenameSpriteSource(manifest, 3, "knight", "rock").empty()); // the manifest would not load
}

TEST_CASE("Renaming a sound or a prefab moves its file and refuses clashes", "[editor][assets]")
{
	const auto folder = FreshFolder("files");
	Write(folder / "music" / "old.ogg", "x");
	Write(folder / "music" / "taken.ogg", "x");

	CHECK_FALSE(RenameSoundFile(folder, "music/old.ogg", "music/taken.ogg").empty());
	CHECK_FALSE(RenameSoundFile(folder, "music/old.ogg", "music/new.wav").empty()); // extension changes
	CHECK_FALSE(RenameSoundFile(folder, "music/old.ogg", "../escape.ogg").empty());
	CHECK_FALSE(RenameSoundFile(folder, "music/old.ogg", "music//x.ogg").empty());
	CHECK_FALSE(RenameSoundFile(folder, "music/old.ogg", "nofolder/x.ogg").empty());
	CHECK(RenameSoundFile(folder, "music/old.ogg", "music/new.ogg").empty());
	CHECK(std::filesystem::exists(folder / "music" / "new.ogg"));
	CHECK_FALSE(std::filesystem::exists(folder / "music" / "old.ogg"));

	Write(folder / "prefabs" / "npc.json", "{}");
	CHECK_FALSE(RenamePrefabFile(folder / "prefabs", "npc", "bad/name").empty());
	CHECK(RenamePrefabFile(folder / "prefabs", "npc", "villager").empty());
	CHECK(std::filesystem::exists(folder / "prefabs" / "villager.json"));
}
