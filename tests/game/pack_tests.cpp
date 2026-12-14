#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "assets.hpp"
#include "audio/soundfile.hpp"
#include "core/assetpack.hpp"
#include "core/assetsource.hpp"
#include "core/json.hpp"
#include "mazescene.hpp"
#include "scenes.hpp"
#include "sounds.hpp"
#include "startup.hpp"

namespace
{
	// Set by tests/CMakeLists.txt to the source folder.
	const std::filesystem::path kAssets{GAME_ASSETS_DIR};

	// The game's real assets folder packed in memory and served as the asset source, standing in for a packaged game.
	struct PackedAssets
	{
		engine::core::PackSource source;
		engine::core::ScopedAssetSource scope;

		static std::unique_ptr<engine::core::AssetPack> Make()
		{
			engine::core::PackWriter writer;
			std::string error;
			const bool added = engine::core::AddFolderToPack(writer, kAssets, error);
			INFO(error);
			REQUIRE(added);
			auto pack = engine::core::AssetPack::OpenMemory(writer.Build(), error);
			INFO(error);
			REQUIRE(pack != nullptr);
			return pack;
		}

		PackedAssets() : source(Make(), kAssets), scope(source) {}
	};
} // namespace

TEST_CASE("The game starts from a pack of its assets exactly as from the loose folder", "[game][pack]")
{
	// Loose first, with the default source.
	const std::optional<game::GameAssets> loose = game::LoadGameAssets(kAssets);
	REQUIRE(loose.has_value());
	const std::optional<game::SceneFiles> looseScenes = game::LoadSceneFolder(kAssets / "scenes");
	REQUIRE(looseScenes.has_value());
	const game::TileMapResult looseMaze = game::LoadMazeScene(kAssets / "scenes" / "level1.json");
	REQUIRE(looseMaze.map.has_value());

	const PackedAssets packed;
	const std::optional<game::GameAssets> assets = game::LoadGameAssets(kAssets);
	REQUIRE(assets.has_value());

	const std::optional<game::SceneFiles> scenes = game::LoadSceneFolder(kAssets / "scenes");
	REQUIRE(scenes.has_value());
	CHECK(scenes->size() == looseScenes->size());
	for (const auto& [name, file] : *looseScenes)
	{
		INFO(name);
		const auto found = scenes->find(name);
		REQUIRE(found != scenes->end());
		CHECK(engine::core::FormatJson(found->second, 0) == engine::core::FormatJson(file, 0));
	}

	const game::TileMapResult maze = game::LoadMazeScene(kAssets / "scenes" / "level1.json");
	REQUIRE(maze.map.has_value());
	CHECK(maze.map->Width() == looseMaze.map->Width());
	CHECK(maze.map->Height() == looseMaze.map->Height());

	// The music file is read through the same source.
	CHECK(engine::audio::LoadSound(kAssets / game::kMusicFile).Ok());
}

TEST_CASE("With a pack in use nothing is read from the loose folder", "[game][pack]")
{
	// A pack that holds only one scene: the others, though they exist on disk, are not there.
	engine::core::PackWriter writer;
	std::string error;
	const std::string scene = R"({ "entities": [] })";
	REQUIRE(writer.Add("scenes/only.json", {reinterpret_cast<const unsigned char*>(scene.data()), scene.size()}, error));
	engine::core::PackSource source(engine::core::AssetPack::OpenMemory(writer.Build(), error), kAssets);
	const engine::core::ScopedAssetSource scope(source);

	const std::optional<game::SceneFiles> scenes = game::LoadSceneFolder(kAssets / "scenes");
	REQUIRE(scenes.has_value());
	CHECK(scenes->size() == 1);
	CHECK(scenes->contains("only"));
	CHECK_FALSE(game::LoadMazeScene(kAssets / "scenes" / "level1.json").map.has_value());
}
