#include <catch2/catch_test_macros.hpp>

#include <optional>

#include "ecs/scheduler.hpp"
#include "ecs/states.hpp"
#include "gameflow.hpp"
#include "graphics/screenfade.hpp"
#include "input/input.hpp"
#include "mazegame.hpp"
#include "screenchange.hpp"
#include "stage.hpp"
#include "testassets.hpp"
#include "tilemap.hpp"

namespace
{
	using engine::graphics::ScreenFade;
	using gametest::Stage;

	constexpr double kStep = 1.0 / 60.0;

	std::optional<game::Screen> gAsked; // what AskSystem requests, once

	void AskSystem(engine::ecs::World& world, const engine::ecs::FrameContext&)
	{
		if (!gAsked) return;
		world.resources.Get<engine::ecs::NextState<game::Screen>>().Set(*gAsked);
		gAsked.reset();
	}

	struct Fixture
	{
		game::MazeGame maze{[]
		{
			game::TileMapResult result = game::ParseTileMap("#######\n#P....#\n#######\n#E#####\n#######\n");
			REQUIRE(result.map.has_value());
			return *result.map;
		}(), gametest::SceneAssets()};
		engine::input::Input input;

		void Update(int steps = 1)
		{
			for (int i = 0; i < steps; ++i)
			{
				maze.Update(kStep, input);
				input.EndUpdate();
			}
		}
		[[nodiscard]] ScreenFade& Fade() { return maze.world.resources.Get<ScreenFade>(); }
		// Asks for a screen from inside the next update, as the game's own systems do (a request made between
		// updates would be applied before the fade system sees it).
		void Ask(game::Screen screen)
		{
			gAsked = screen;
			if (!hooked)
			{
				maze.scheduler.Add(engine::ecs::Phase::Input, "TestAsk", AskSystem);
				hooked = true;
			}
		}
		bool hooked = false;
	};
} // namespace

TEST_CASE("Screens change at once while fading is off", "[game][screenchange]")
{
	Fixture f;
	f.Update();
	REQUIRE(gametest::StageOf(f.maze) == Stage::Title);
	f.Ask(game::Screen::Options);
	f.Update(2);
	CHECK(gametest::StageOf(f.maze) == Stage::Options);
	CHECK(f.Fade().IsClear());
}

TEST_CASE("With fading on, a screen change waits for black", "[game][screenchange]")
{
	Fixture f;
	f.maze.world.resources.Get<game::ScreenChange>().enabled = true;
	f.Update();
	f.Ask(game::Screen::Options);
	f.Update();
	// The old screen stays while the picture fades out.
	CHECK(gametest::StageOf(f.maze) == Stage::Title);
	CHECK(f.Fade().GetPhase() == ScreenFade::Phase::FadingOut);

	float opacityBeforeChange = 0.0f; // how black it was just before the update in which the screen changed
	for (int i = 0; i < 120 && gametest::StageOf(f.maze) == Stage::Title; ++i)
	{
		opacityBeforeChange = f.Fade().Opacity();
		f.Update();
	}
	CHECK(gametest::StageOf(f.maze) == Stage::Options);
	CHECK(opacityBeforeChange == 1.0f);

	f.Update(60);
	CHECK(f.Fade().IsClear());
	CHECK(gametest::StageOf(f.maze) == Stage::Options);
}

TEST_CASE("A request made while fading out replaces the pending one", "[game][screenchange]")
{
	Fixture f;
	f.maze.world.resources.Get<game::ScreenChange>().enabled = true;
	f.Update();
	f.Ask(game::Screen::Options);
	f.Update();
	REQUIRE(f.Fade().GetPhase() == ScreenFade::Phase::FadingOut);
	f.Ask(game::Screen::Help); // a one-shot request, made in the middle of the fade
	f.Update(120);
	CHECK(gametest::StageOf(f.maze) == Stage::Help);
	CHECK(f.Fade().IsClear());
}

TEST_CASE("Asking for the current screen does not fade", "[game][screenchange]")
{
	Fixture f;
	f.maze.world.resources.Get<game::ScreenChange>().enabled = true;
	f.Update();
	f.Ask(game::Screen::Title);
	f.Update(10);
	CHECK(f.Fade().IsClear());
}
