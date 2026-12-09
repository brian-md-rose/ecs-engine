#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

#include "application/application.hpp"
#include "devui/overlay.hpp"
#include "devui/perfwidget.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"

namespace
{
	using engine::application::Application;
	using engine::application::ApplicationConfig;
	using engine::application::Game;
	using engine::devui::PerfFrame;
	using engine::devui::PerfHistory;
	using engine::devui::TimedGame;

	[[maybe_unused]] const bool kOffscreenChosen = []
	{
#ifdef _WIN32
		char* chosen = nullptr;
		std::size_t length = 0;
		if (_dupenv_s(&chosen, &length, "SDL_VIDEO_DRIVER") != 0 || chosen == nullptr)
		{
			_putenv_s("SDL_VIDEO_DRIVER", "offscreen");
		}
		std::free(chosen);
#else
		setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
#endif
		return true;
	}();

	class CountingGame final : public Game
	{
	public:
		void Update(double, const engine::input::Input&, engine::audio::AudioDevice*) override { ++updates; }
		void Render(engine::graphics::Renderer&, double) override { ++renders; }
		[[nodiscard]] bool WantsToQuit() const override { return updates >= 6; }
		[[nodiscard]] bool ShowSystemCursor() const override { return false; }

		int updates = 0;
		int renders = 0;
	};
} // namespace

TEST_CASE("PerfHistory averages the render time over the frames it holds", "[devui][perf]")
{
	PerfHistory history(2);
	CHECK(history.AverageRenderMs() == 0.0F);
	history.Add({.frameMs = 10.0F, .updateMs = 1.0F, .renderMs = 2.0F, .entities = 5});
	history.Add({.frameMs = 20.0F, .updateMs = 3.0F, .renderMs = 4.0F, .entities = 5});
	CHECK(history.AverageRenderMs() == 3.0F);
	history.Add({.frameMs = 30.0F, .updateMs = 5.0F, .renderMs = 6.0F, .entities = 5}); // pushes the first out
	CHECK(history.AverageRenderMs() == 5.0F);
	CHECK(history.Frames().Size() == 2);
}

TEST_CASE("TimedGame passes the game's answers through", "[devui][perf]")
{
	CountingGame game;
	TimedGame timed(game);
	CHECK_FALSE(timed.ShowSystemCursor());
	CHECK_FALSE(timed.WantsToQuit());
	CHECK(timed.TakeUpdateMs() == 0.0);
}

TEST_CASE("The performance widget draws as an overlay window and TimedGame times the game", "[devui][perf][application]")
{
	ApplicationConfig config;
	config.title = "devui test";
	config.vsync = false;
	config.frameCap = 0;
	Application app(config);
	CountingGame game;
	TimedGame timed(game);
	engine::ecs::World world;
	engine::devui::Overlay overlay;
	engine::devui::AddPerfWidget(overlay, timed, world, nullptr);
	app.SetEditorHost(&overlay);
	if (app.Run(timed) != 0) SKIP("no offscreen video driver");

	CHECK(game.updates >= 6);
	CHECK(game.renders > 0);
	CHECK(timed.RenderMs() >= 0.0);
	CHECK(overlay.IsOverlayWindowOn("Performance widget"));
}
