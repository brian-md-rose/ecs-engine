#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL.h>

#include <cstdlib>
#include <functional>

#include "application/application.hpp"
#include "devui/overlay.hpp"

// Live smoke tests of devui::Overlay: the real Application on SDL's offscreen video driver, for a few
// frames, with no editor in the build. If a machine can't make even that window, the tests skip.
namespace
{
	using engine::application::Application;
	using engine::application::ApplicationConfig;
	using engine::application::Game;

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

	// Runs for a few updates, pressing F1 on the second when asked, then asks to quit.
	class ScriptedGame final : public Game
	{
	public:
		void Update(double, const engine::input::Input&, engine::audio::AudioDevice*) override
		{
			++updates;
			if (pressF1 && updates == 2)
			{
				SDL_Event event{};
				event.type = SDL_EVENT_KEY_DOWN;
				event.key.scancode = SDL_SCANCODE_F1;
				event.key.key = SDLK_F1;
				event.key.down = true;
				SDL_PushEvent(&event);
			}
		}
		void Render(engine::graphics::Renderer&, double) override { ++renders; }
		[[nodiscard]] bool WantsToQuit() const override { return updates >= 6; }

		int updates = 0;
		int renders = 0;
		bool pressF1 = false;
	};

	ApplicationConfig TestConfig()
	{
		ApplicationConfig config;
		config.title = "devui test";
		config.vsync = false;
		config.frameCap = 0;
		return config;
	}
} // namespace

TEST_CASE("Overlay panels and overlay windows are found by name", "[devui]")
{
	engine::devui::Overlay overlay;
	overlay.AddPanel("Panel", [] {});
	overlay.AddOverlayWindow("Readout", [] {}, false);

	CHECK(overlay.HasPanel("Panel"));
	CHECK_FALSE(overlay.HasPanel("Readout"));
	CHECK(overlay.SetPanelOpen("Panel", true));
	CHECK(overlay.SetPanelSize("Panel", 200, 100));
	CHECK_FALSE(overlay.SetPanelOpen("Missing", true));

	CHECK_FALSE(overlay.IsOverlayWindowOn("Readout")); // added off
	CHECK(overlay.SetOverlayWindowOn("Readout", true));
	CHECK(overlay.IsOverlayWindowOn("Readout"));
	CHECK_FALSE(overlay.SetOverlayWindowOn("Missing", true));
	CHECK_FALSE(overlay.IsOverlayWindowOn("Missing"));
}

TEST_CASE("A hidden overlay still draws its overlay windows, and not its panels", "[devui][application]")
{
	Application app(TestConfig());
	ScriptedGame game; // no F1: the overlay stays hidden
	engine::devui::Overlay overlay;
	int windowCalls = 0;
	int panelCalls = 0;
	overlay.AddOverlayWindow("Readout", [&windowCalls] { ++windowCalls; });
	overlay.AddPanel("Panel", [&panelCalls] { ++panelCalls; });
	overlay.SetPanelOpen("Panel", true);
	app.SetEditorHost(&overlay);
	if (app.Run(game) != 0) SKIP("no offscreen video driver");

	CHECK_FALSE(overlay.IsVisible());
	CHECK(windowCalls > 0);
	CHECK(windowCalls <= game.renders);
	CHECK(panelCalls == 0);
}

TEST_CASE("A switched-off overlay window is not drawn", "[devui][application]")
{
	Application app(TestConfig());
	ScriptedGame game;
	engine::devui::Overlay overlay;
	int windowCalls = 0;
	overlay.AddOverlayWindow("Readout", [&windowCalls] { ++windowCalls; }, false);
	app.SetEditorHost(&overlay);
	if (app.Run(game) != 0) SKIP("no offscreen video driver");

	CHECK(windowCalls == 0);
}

TEST_CASE("F1 shows the panels and the overlay windows go on being drawn", "[devui][application]")
{
	Application app(TestConfig());
	ScriptedGame game;
	game.pressF1 = true;
	engine::devui::Overlay overlay;
	int windowCalls = 0;
	int panelCalls = 0;
	overlay.AddOverlayWindow("Readout", [&windowCalls] { ++windowCalls; });
	overlay.AddPanel("Panel", [&panelCalls] { ++panelCalls; });
	overlay.SetPanelOpen("Panel", true);
	app.SetEditorHost(&overlay);
	if (app.Run(game) != 0) SKIP("no offscreen video driver");

	CHECK(overlay.IsVisible());
	CHECK(panelCalls > 0);
	CHECK(windowCalls > panelCalls); // drawn for the frames before F1 as well
}
