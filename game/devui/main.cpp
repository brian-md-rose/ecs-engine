#include <SDL3/SDL_main.h> // provides WinMain when the game is a Windows GUI app (see game/CMakeLists.txt)

#include "application/application.hpp"
#include "core/frametimings.hpp"
#include "core/log.hpp"
#include "core/paths.hpp"
#include "core/sdllog.hpp"
#include "devui/overlay.hpp"
#include "devui/perfwidget.hpp"
#include "graphics/screenshot.hpp"
#include "mazegame.hpp"
#include "save.hpp"
#include "screenchange.hpp"

// The reference devui integration (ENGINE_BUILD_DEVUI): Tangle Run with Dear ImGui debug tools but without the
// editor. The performance widget stays on screen; F1 shows the overlay, whose Debug menu switches the widget off.
using engine::application::Application;

int main(int argc, char** argv)
{
	const std::filesystem::path logFolder =
	    engine::core::SaveDirectory(game::kSaveOrganisation, game::kSaveApplication);
	const engine::core::LogSession logging(
	    {.file = logFolder.empty() ? std::filesystem::path() : logFolder / "log.txt"});
	engine::core::RouteSdlLog();

	Application app(game::MazeGame::kConfig);
	app.SetScreenshotFolder(engine::graphics::ScreenshotDirectory(logFolder));
	app.SetScreenshotArgs(engine::graphics::ParseScreenshotArgs(argc, argv));
	app.SetBenchArgs(engine::core::ParseBenchArgs(argc, argv));
	game::MazeGame game;
	if (!game.IsValid()) return 1;
	game.world.resources.Get<game::ScreenChange>().enabled = true;

	// A layout file of its own: not the editor's, whose dock data means nothing here.
	engine::devui::Overlay overlay;
	if (!logFolder.empty()) overlay.SetLayoutFile(logFolder / "devui.ini");
	engine::devui::TimedGame timed(game);
	engine::devui::AddPerfWidget(overlay, timed, game.world, &game.scheduler, game::MazeGame::kConfig.updateRate);
	app.SetEditorHost(&overlay);
	return app.Run(timed);
}
