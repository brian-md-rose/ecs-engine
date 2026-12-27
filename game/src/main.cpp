#include <SDL3/SDL_main.h> // provides WinMain when the game is a Windows GUI app (see game/CMakeLists.txt)

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include "application/application.hpp"
#include "core/assetpack.hpp"
#include "core/frametimings.hpp"
#include "core/log.hpp"
#include "core/paths.hpp"
#include "core/sdllog.hpp"
#include "graphics/screenshot.hpp"
#include "mazegame.hpp"
#include "save.hpp"
#include "screenchange.hpp"

using engine::application::Application;

// On the web the browser owns the loop: Application::Run starts it and unwinds main without returning, which would
// destroy these locals while the loop still uses them. static keeps them alive for the life of the page.
#ifdef __EMSCRIPTEN__
#define GAME_KEEP static
#else
#define GAME_KEEP
#endif

int main(int argc, char** argv) // SDL_main.h renames this to SDL_main and calls it with argc and argv
{
	// Next to the save file. The game is a GUI app in Release, where nobody sees the console.
	const std::filesystem::path logFolder =
	    engine::core::SaveDirectory(game::kSaveOrganisation, game::kSaveApplication);
	GAME_KEEP const engine::core::LogSession logging(
	    {.file = logFolder.empty() ? std::filesystem::path() : logFolder / "log.txt"});
	engine::core::RouteSdlLog(); // SDL's own messages go to the same file

	// A packaged game keeps its assets in assets.pak next to the executable; without one (a development build) they are
	// loose files in assets/. With a pack, nothing is read from assets/.
	const std::filesystem::path exeFolder = engine::core::ExecutableDirectory();
	std::error_code packStatus;
#ifdef GAME_PACK_KEY_HEX
	// A game built with a key never falls back to loose files: without its pack there is nothing to trust.
	if (!std::filesystem::exists(exeFolder / "assets.pak", packStatus))
	{
		engine::core::LogError("assets.pak is missing");
		return 1;
	}
#endif
	if (std::filesystem::exists(exeFolder / "assets.pak", packStatus))
	{
		std::string packError;
		// With a key built in (ENGINE_PACK_KEY_FILE) only a pack sealed with it opens; without one, only a plain pack.
		const engine::core::PackKey* key = nullptr;
#ifdef GAME_PACK_KEY_HEX
		const std::optional<engine::core::PackKey> packKey = engine::core::ParsePackKey(GAME_PACK_KEY_HEX, GAME_PACK_KEY_ID);
		if (!packKey)
		{
			engine::core::LogError("the key built into this game is not valid");
			return 1;
		}
		key = &*packKey;
#endif
		if (!engine::core::UseAssetPack(exeFolder / "assets.pak", exeFolder / "assets", packError, key))
		{
			engine::core::LogError("assets.pak: " + packError);
			return 1;
		}
	}

	GAME_KEEP Application app(game::MazeGame::kConfig);
	app.SetScreenshotFolder(engine::graphics::ScreenshotDirectory(logFolder));
	app.SetScreenshotArgs(engine::graphics::ParseScreenshotArgs(argc, argv));
	app.SetBenchArgs(engine::core::ParseBenchArgs(argc, argv));
	GAME_KEEP game::MazeGame game;
	if (!game.IsValid()) return 1; // the maze couldn't be loaded; the error is in the log
	game.world.resources.Get<game::ScreenChange>().enabled = true; // fade between screens
	return app.Run(game);
}
