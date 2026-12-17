#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "core/assetpack.hpp"
#include "core/json.hpp"
#include "core/version.hpp"
#include "editor/buildsettings.hpp"

namespace fs = std::filesystem;
using namespace engine::editor;

namespace
{
	void Write(const fs::path& file, const std::string& text)
	{
		fs::create_directories(file.parent_path());
		std::ofstream out(file, std::ios::binary);
		out << text;
	}

	struct Sandbox
	{
		static inline int counter = 0;
		fs::path root =
		    fs::temp_directory_path() / ("ecs-engine-buildsettings-test-" +
		                                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
		                                 "-" + std::to_string(++counter));

		Sandbox()
		{
			fs::remove_all(root);
			Write(root / "assets" / "scenes" / "title.json", "{}");
			Write(root / "assets" / "scenes" / "level1.json", "{}");
			Write(root / "assets" / "scenes" / "extra.json", "{}");
			Write(root / "assets" / "sprites" / "a.sheet", "x");
			Write(root / "bin" / "game.exe", "exe");
		}
		~Sandbox()
		{
			std::error_code error;
			fs::remove_all(root, error);
		}

		[[nodiscard]] BuildSettingsConfig Config() const
		{
			BuildSettingsConfig config;
			config.sceneFolder = root / "assets" / "scenes";
			config.assetFolder = root / "assets";
			config.gameName = "Test";
			config.engineVersion = "1.2.3";
			return config;
		}

		[[nodiscard]] BuildSettings Settings() const
		{
			BuildSettings settings;
			settings.scenes = {"level1", "title"};
			settings.startupScene = "title";
			settings.gameExe = (root / "bin" / "game.exe").string();
			settings.outputFolder = (root / "out").string();
			settings.packAssets = false; // most tests look at the copied files; the pack tests turn it on
			settings.encryptPack = false; // and at plain packs; the encryption tests turn it on
			return settings;
		}
	};
} // namespace

TEST_CASE("Scenes are listed by name, sorted", "[buildsettings]")
{
	const Sandbox box;
	CHECK(ListSceneNames(box.root / "assets" / "scenes") == std::vector<std::string>{"extra", "level1", "title"});
	CHECK(ListSceneNames(box.root / "nowhere").empty());
}

TEST_CASE("Build settings round-trip through a file", "[buildsettings]")
{
	const Sandbox box;
	const fs::path file = box.root / "settings.json";
	CHECK(LoadBuildSettings(file) == BuildSettings{}); // missing: the defaults
	BuildSettings settings = box.Settings();
	settings.keyId = 7;
	REQUIRE(SaveBuildSettings(file, settings));
	// Paths are written with forward slashes (the same place, however they were typed).
	std::replace(settings.gameExe.begin(), settings.gameExe.end(), '\\', '/');
	std::replace(settings.outputFolder.begin(), settings.outputFolder.end(), '\\', '/');
	CHECK(LoadBuildSettings(file) == settings);
}

TEST_CASE("The settings file has forward slashes only and a whole-number key id", "[buildsettings]")
{
	const Sandbox box;
	const fs::path file = box.root / "settings.json";
	BuildSettings settings = box.Settings();
	settings.outputFolder = box.root.generic_string() + "\\out/mixed";
	settings.keyFile = box.root.generic_string() + "/game.packkey";
	settings.keyId = 1;
	REQUIRE(SaveBuildSettings(file, settings));
	const engine::core::JsonResult parsed = engine::core::LoadJson(file);
	REQUIRE(parsed.value.has_value());
	CHECK(parsed.value->Find("keyId")->AsInt() == 1); // an integer in the file, not 1.0
	CHECK(parsed.value->Find("outputFolder")->AsString()->find('\\') == std::string_view::npos);
}

TEST_CASE("The manifest records the engine version even when the game does not pass one", "[buildsettings]")
{
	const Sandbox box;
	BuildSettingsConfig config = box.Config();
	config.engineVersion.clear();
	const auto manifest = BuildManifest(config, box.Settings(), {});
	CHECK(*manifest.Find("engineVersion")->AsString() == engine::kVersionString);
}

TEST_CASE("Build problems name what is wrong", "[buildsettings]")
{
	const Sandbox box;
	const std::vector<std::string> available = {"extra", "level1", "title"};
	CHECK(BuildProblems(box.Settings(), available).empty());

	BuildSettings none = box.Settings();
	none.scenes.clear();
	CHECK_FALSE(BuildProblems(none, available).empty());

	BuildSettings badStartup = box.Settings();
	badStartup.startupScene = "extra"; // not ticked
	CHECK_FALSE(BuildProblems(badStartup, available).empty());

	BuildSettings gone = box.Settings();
	gone.scenes.emplace_back("deleted");
	CHECK_FALSE(BuildProblems(gone, available).empty());

	BuildSettings noExe = box.Settings();
	noExe.gameExe = (box.root / "bin" / "missing.exe").string();
	CHECK_FALSE(BuildProblems(noExe, available).empty());

	BuildSettings noOutput = box.Settings();
	noOutput.outputFolder.clear();
	CHECK_FALSE(BuildProblems(noOutput, available).empty());
}

TEST_CASE("The manifest lists the game, the startup scene, the scenes and the files", "[buildsettings]")
{
	const Sandbox box;
	const auto manifest = BuildManifest(box.Config(), box.Settings(), {"a", "b"});
	REQUIRE(manifest.Find("game") != nullptr);
	CHECK(*manifest.Find("game")->AsString() == "Test");
	CHECK(*manifest.Find("engineVersion")->AsString() == "1.2.3");
	CHECK(*manifest.Find("startupScene")->AsString() == "title");
	CHECK(manifest.Find("scenes")->AsArray()->size() == 2);
	CHECK(manifest.Find("files")->AsArray()->size() == 2);
}

TEST_CASE("Packaging copies the exe and assets, leaves out unpicked scenes and writes the manifest", "[buildsettings]")
{
	const Sandbox box;
	const BuildSettings settings = box.Settings();
	const PackageResult result = PackageGame(box.Config(), settings);
	REQUIRE(result.ok);
	const fs::path out = box.root / "out";
	CHECK(fs::exists(out / "game.exe"));
	CHECK(fs::exists(out / "assets" / "scenes" / "title.json"));
	CHECK(fs::exists(out / "assets" / "scenes" / "level1.json"));
	CHECK_FALSE(fs::exists(out / "assets" / "scenes" / "extra.json"));
	CHECK(fs::exists(out / "assets" / "sprites" / "a.sheet"));

	const auto manifest = engine::core::LoadJson(out / "build.json");
	REQUIRE(manifest.value.has_value());
	CHECK(*manifest.value->Find("startupScene")->AsString() == "title");
	CHECK(manifest.value->Find("files")->AsArray()->size() == result.files);

	// A second package replaces the assets: a scene dropped from the list is gone.
	BuildSettings fewer = settings;
	fewer.scenes = {"title"};
	REQUIRE(PackageGame(box.Config(), fewer).ok);
	CHECK_FALSE(fs::exists(out / "assets" / "scenes" / "level1.json"));
}

TEST_CASE("Packaging refuses an output that would overwrite the source assets or the exe", "[buildsettings]")
{
	const Sandbox box;
	BuildSettings inAssets = box.Settings();
	inAssets.outputFolder = box.root.string(); // out/assets would be the source assets
	const PackageResult first = PackageGame(box.Config(), inAssets);
	CHECK_FALSE(first.ok);
	CHECK(fs::exists(box.root / "assets" / "scenes" / "title.json"));

	BuildSettings onExe = box.Settings();
	onExe.outputFolder = (box.root / "bin").string();
	CHECK_FALSE(PackageGame(box.Config(), onExe).ok);
	CHECK(fs::exists(box.root / "bin" / "game.exe"));
}

TEST_CASE("Packaging leaves alone an assets folder it did not make, and keeps the last package if the source is gone",
          "[buildsettings]")
{
	const Sandbox box;
	Write(box.root / "out" / "assets" / "mine.txt", "keep");
	CHECK_FALSE(PackageGame(box.Config(), box.Settings()).ok);
	CHECK(fs::exists(box.root / "out" / "assets" / "mine.txt"));

	fs::remove_all(box.root / "out");
	REQUIRE(PackageGame(box.Config(), box.Settings()).ok);
	BuildSettingsConfig missing = box.Config();
	missing.assetFolder = box.root / "nope";
	missing.sceneFolder = box.root / "nope" / "scenes";
	CHECK_FALSE(PackageGame(missing, box.Settings()).ok);
	CHECK(fs::exists(box.root / "out" / "assets" / "scenes" / "title.json"));
}

TEST_CASE("Unpicked scenes are left out wherever the scene folder is below the assets", "[buildsettings]")
{
	const Sandbox box;
	Write(box.root / "assets" / "levels" / "one.json", "{}");
	Write(box.root / "assets" / "levels" / "two.json", "{}");
	BuildSettingsConfig config = box.Config();
	config.sceneFolder = box.root / "assets" / "levels";
	BuildSettings settings = box.Settings();
	settings.scenes = {"one"};
	settings.startupScene = "one";
	REQUIRE(PackageGame(config, settings).ok);
	CHECK(fs::exists(box.root / "out" / "assets" / "levels" / "one.json"));
	CHECK_FALSE(fs::exists(box.root / "out" / "assets" / "levels" / "two.json"));

	config.sceneFolder = box.root / "elsewhere";
	CHECK_FALSE(PackageGame(config, settings).ok);
}

TEST_CASE("A package that fails part way can be redone", "[buildsettings]")
{
	const Sandbox box;
	fs::create_directories(box.root / "out" / "game.exe"); // the exe copy fails after the assets are copied
	CHECK_FALSE(PackageGame(box.Config(), box.Settings()).ok);
	fs::remove_all(box.root / "out" / "game.exe");
	CHECK(PackageGame(box.Config(), box.Settings()).ok);
}

TEST_CASE("A relative asset folder still leaves out unpicked scenes", "[buildsettings]")
{
	const Sandbox box;
	const fs::path before = fs::current_path();
	fs::current_path(box.root);
	BuildSettingsConfig config = box.Config();
	config.assetFolder = "assets/../assets";
	config.sceneFolder = "assets/scenes";
	const PackageResult result = PackageGame(config, box.Settings());
	fs::current_path(before);
	REQUIRE(result.ok);
	CHECK_FALSE(fs::exists(box.root / "out" / "assets" / "scenes" / "extra.json"));
}

TEST_CASE("Unpicked scenes are left out when the scene folder is the assets folder", "[buildsettings]")
{
	const Sandbox box;
	Write(box.root / "flat" / "a.json", "{}");
	Write(box.root / "flat" / "b.json", "{}");
	Write(box.root / "flat" / "keep.txt", "x");
	BuildSettingsConfig config = box.Config();
	config.assetFolder = box.root / "flat";
	config.sceneFolder = box.root / "flat";
	BuildSettings settings = box.Settings();
	settings.scenes = {"a"};
	settings.startupScene = "a";
	REQUIRE(PackageGame(config, settings).ok);
	CHECK(fs::exists(box.root / "out" / "assets" / "a.json"));
	CHECK_FALSE(fs::exists(box.root / "out" / "assets" / "b.json"));
	CHECK(fs::exists(box.root / "out" / "assets" / "keep.txt"));
}

TEST_CASE("Packing writes one assets.pak with the picked scenes and no assets folder", "[buildsettings][pack]")
{
	const Sandbox box;
	BuildSettings settings = box.Settings();
	settings.packAssets = true;
	const PackageResult result = PackageGame(box.Config(), settings);
	INFO(result.message);
	REQUIRE(result.ok);
	const fs::path out = box.root / "out";
	CHECK(fs::exists(out / "game.exe"));
	CHECK(fs::exists(out / "assets.pak"));
	CHECK_FALSE(fs::exists(out / "assets"));

	std::string error;
	const auto pack = engine::core::AssetPack::OpenFile(out / "assets.pak", error);
	INFO(error);
	REQUIRE(pack != nullptr);
	CHECK(pack->Find("scenes/title.json") != nullptr);
	CHECK(pack->Find("scenes/level1.json") != nullptr);
	CHECK(pack->Find("scenes/extra.json") == nullptr); // not picked
	CHECK(pack->Find("sprites/a.sheet") != nullptr);
	CHECK(pack->Entries().size() == 3);

	const auto manifest = engine::core::LoadJson(out / "build.json");
	REQUIRE(manifest.value.has_value());
	CHECK(manifest.value->Find("files")->AsArray()->size() == result.files);
	bool listed = false;
	for (const auto& file : *manifest.value->Find("files")->AsArray()) listed |= file.AsString() == "assets.pak";
	CHECK(listed);
}

TEST_CASE("Switching between a pack and a folder removes the other form", "[buildsettings][pack]")
{
	const Sandbox box;
	const fs::path out = box.root / "out";
	BuildSettings loose = box.Settings();
	BuildSettings packed = loose;
	packed.packAssets = true;

	REQUIRE(PackageGame(box.Config(), loose).ok);
	CHECK(fs::exists(out / "assets" / "scenes" / "title.json"));
	REQUIRE(PackageGame(box.Config(), packed).ok);
	CHECK(fs::exists(out / "assets.pak"));
	CHECK_FALSE(fs::exists(out / "assets")); // the game would otherwise have two places to look
	REQUIRE(PackageGame(box.Config(), loose).ok);
	CHECK_FALSE(fs::exists(out / "assets.pak")); // a stale pack would win over the fresh folder
	CHECK(fs::exists(out / "assets" / "scenes" / "title.json"));
}

TEST_CASE("Packing leaves alone an assets.pak it did not make", "[buildsettings][pack]")
{
	const Sandbox box;
	Write(box.root / "out" / "assets.pak", "someone else's");
	BuildSettings settings = box.Settings();
	settings.packAssets = true;
	const PackageResult result = PackageGame(box.Config(), settings);
	CHECK_FALSE(result.ok);
	CHECK(fs::exists(box.root / "out" / "assets.pak"));
	CHECK(result.message.find("not from a package") != std::string::npos);
}

TEST_CASE("The pack setting is saved and defaults to on", "[buildsettings][pack]")
{
	const Sandbox box;
	const fs::path file = box.root / "settings.json";
	BuildSettings settings = box.Settings();
	CHECK_FALSE(settings.packAssets);
	REQUIRE(SaveBuildSettings(file, settings));
	CHECK_FALSE(LoadBuildSettings(file).packAssets);
	settings.packAssets = true;
	REQUIRE(SaveBuildSettings(file, settings));
	CHECK(LoadBuildSettings(file).packAssets);

	Write(box.root / "old.json", R"({ "scenes": ["title"], "gameExe": "g", "outputFolder": "o" })"); // before the setting
	CHECK(LoadBuildSettings(box.root / "old.json").packAssets);
}

TEST_CASE("A package that fails while packing keeps the last package's pack", "[buildsettings][pack]")
{
	const Sandbox box;
	BuildSettings settings = box.Settings();
	settings.packAssets = true;
	REQUIRE(PackageGame(box.Config(), settings).ok);
	const fs::path pak = box.root / "out" / "assets.pak";
	const auto before = fs::file_size(pak);

	fs::remove(box.root / "bin" / "game.exe"); // a missing exe is refused up front
	CHECK_FALSE(PackageGame(box.Config(), settings).ok);
	CHECK(fs::exists(pak));

	settings.gameExe = (box.root / "bin" / "game.exe").string();
	Write(box.root / "bin" / "game.exe", "exe");
	fs::remove_all(box.root / "assets"); // nothing to pack from: refused before any old file is touched
	CHECK_FALSE(PackageGame(box.Config(), settings).ok);
	CHECK(fs::exists(pak));
	CHECK(fs::file_size(pak) == before);
}

TEST_CASE("A key file makes the package's assets.pak encrypted", "[buildsettings][pack][crypto]")
{
	const Sandbox box;
	const std::string hex = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
	Write(box.root / "game.packkey", hex + "\n");
	BuildSettings settings = box.Settings();
	settings.packAssets = true;
	settings.encryptPack = true;
	settings.keyFile = (box.root / "game.packkey").string();
	settings.keyId = 4;
	const PackageResult result = PackageGame(box.Config(), settings);
	INFO(result.message);
	REQUIRE(result.ok);
	const fs::path pak = box.root / "out" / "assets.pak";

	std::string error;
	CHECK(engine::core::AssetPack::OpenFile(pak, error) == nullptr); // no key: refused
	const auto key = engine::core::ParsePackKey(hex, 4);
	REQUIRE(key.has_value());
	const auto pack = engine::core::AssetPack::OpenFile(pak, error, &*key);
	INFO(error);
	REQUIRE(pack != nullptr);
	CHECK(pack->Find("scenes/title.json") != nullptr);

	settings.keyFile = (box.root / "missing.packkey").string();
	const PackageResult missing = PackageGame(box.Config(), settings);
	CHECK_FALSE(missing.ok);
	CHECK(missing.message.find("key file") != std::string::npos);
}

TEST_CASE("The key file and id are saved with the settings", "[buildsettings][pack][crypto]")
{
	const Sandbox box;
	const fs::path file = box.root / "settings.json";
	BuildSettings settings = box.Settings();
	CHECK(settings.keyId == 1);
	settings.keyFile = "keys/game.packkey";
	settings.keyId = 7;
	REQUIRE(SaveBuildSettings(file, settings));
	const BuildSettings loaded = LoadBuildSettings(file);
	CHECK(loaded.keyFile == "keys/game.packkey");
	CHECK(loaded.keyId == 7);
	Write(box.root / "old.json", R"({ "scenes": ["title"], "keyId": 0 })");
	CHECK(LoadBuildSettings(box.root / "old.json").keyId == 1); // 0 isn't a key id
	Write(box.root / "big.json", R"({ "scenes": ["title"], "keyId": 4000000000 })");
	CHECK(LoadBuildSettings(box.root / "big.json").keyId == 1); // the panel's number box is an int
}

TEST_CASE("Encrypting needs a generated key file; unticking it writes a plain, readable pack", "[buildsettings][pack][crypto]")
{
	const Sandbox box;
	BuildSettings settings = box.Settings();
	settings.packAssets = true;
	CHECK(BuildSettings{}.encryptPack); // on by default
	const fs::path pak = box.root / "out" / "assets.pak";
	const auto contents = [&]
	{
		std::ifstream in(pak, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	};

	// Encrypt on, no key: refused, with a reason, and nothing written.
	settings.encryptPack = true;
	settings.keyFile.clear();
	CHECK_FALSE(BuildProblems(settings, {"title", "level1"}).empty());
	const PackageResult refused = PackageGame(box.Config(), settings);
	CHECK_FALSE(refused.ok);
	CHECK(refused.message.find("key file") != std::string::npos);
	CHECK_FALSE(fs::exists(pak));

	// A generated key: encrypted, names hidden.
	const fs::path keyFile = box.root / "assets.packkey";
	std::string keyError;
	REQUIRE(engine::core::WritePackKeyFile(keyFile, keyError));
	settings.keyFile = keyFile.string();
	REQUIRE(PackageGame(box.Config(), settings).ok);
	CHECK(contents().find("title.json") == std::string::npos);
	CHECK(contents().find("scenes/") == std::string::npos);

	// Unticked: a plain pack that opens with no key.
	settings.encryptPack = false;
	REQUIRE(PackageGame(box.Config(), settings).ok);
	CHECK(contents().find("scenes/title.json") != std::string::npos);
	std::string error;
	CHECK(engine::core::AssetPack::OpenFile(pak, error) != nullptr);

	const fs::path file = box.root / "settings.json";
	REQUIRE(SaveBuildSettings(file, settings));
	CHECK_FALSE(LoadBuildSettings(file).encryptPack);
	Write(box.root / "old.json", R"({ "scenes": ["title"] })");
	CHECK(LoadBuildSettings(box.root / "old.json").encryptPack); // settings from before the option
}
