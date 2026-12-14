#include <SDL3/SDL_main.h> // provides WinMain when the game is a Windows GUI app (see game/CMakeLists.txt)

#include <filesystem>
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

int main(int argc, char** argv) // SDL_main.h renames this to SDL_main and calls it with argc and argv
{
	// Next to the save file. The game is a GUI app in Release, where nobody sees the console.
	const std::filesystem::path logFolder =
	    engine::core::SaveDirectory(game::kSaveOrganisation, game::kSaveApplication);
	const engine::core::LogSession logging(
	    {.file = logFolder.empty() ? std::filesystem::path() : logFolder / "log.txt"});
	engine::core::RouteSdlLog(); // SDL's own messages go to the same file

	// A packaged game keeps its assets in assets.pak next to the executable; without one (a development build) they are
	// loose files in assets/. With a pack, nothing is read from assets/.
	const std::filesystem::path exeFolder = engine::core::ExecutableDirectory();
	std::error_code packStatus;
	if (std::filesystem::exists(exeFolder / "assets.pak", packStatus))
	{
		std::string packError;
		if (!engine::core::UseAssetPack(exeFolder / "assets.pak", exeFolder / "assets", packError))
		{
			engine::core::LogError("assets.pak: " + packError);
			return 1;
		}
	}

	Application app(game::MazeGame::kConfig);
	app.SetScreenshotFolder(engine::graphics::ScreenshotDirectory(logFolder));
	app.SetScreenshotArgs(engine::graphics::ParseScreenshotArgs(argc, argv));
	app.SetBenchArgs(engine::core::ParseBenchArgs(argc, argv));
	game::MazeGame game;
	if (!game.IsValid()) return 1; // the maze couldn't be loaded; the error is in the log
	game.world.resources.Get<game::ScreenChange>().enabled = true; // fade between screens
	return app.Run(game);
}
