#include <catch2/catch_test_macros.hpp>

#include "components.hpp"
#include "ecs/lifetime.hpp"
#include "ecs/particles.hpp"
#include "effects.hpp"
#include "events.hpp"
#include "graphics/renderer2d.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
#include "mazegame.hpp"
#include "testassets.hpp"
#include "tilemap.hpp"

namespace
{
	using engine::ecs::Entity;

	constexpr double kStep = 1.0 / 60.0;

	[[nodiscard]] game::MazeGame MakeGame()
	{
		game::TileMapResult result = game::ParseTileMap("#####\n#.P.#\n#####\n#E###\n#####\n");
		REQUIRE(result.map.has_value());
		return game::MazeGame{*result.map, gametest::SceneAssets()};
	}

	[[nodiscard]] int Count(game::MazeGame& maze, bool particles)
	{
		int n = 0;
		if (particles)
			maze.world.registry.Each<engine::ecs::Particle>([&](Entity, const engine::ecs::Particle&)
			{
				++n;
			});
		else
			maze.world.registry.Each<engine::ecs::ParticleEmitter>([&](Entity, const engine::ecs::ParticleEmitter&)
			{
				++n;
			});
		return n;
	}
} // namespace

TEST_CASE("Being caught shakes the camera, and the shake dies away", "[game][effects]")
{
	game::MazeGame maze = MakeGame();
	auto& camera = maze.world.resources.Get<engine::graphics::Renderer2D>().camera;
	maze.world.events.Publish(game::PlayerCaught{});
	maze.world.events.Deliver(maze.world);
	CHECK(maze.world.resources.Get<game::ScreenShake>().shake.Trauma() > 0.5f);
	engine::input::Input input;
	for (int i = 0; i < 60 * 5; ++i)
	{
		maze.Update(kStep, input);
		input.EndUpdate();
	}
	CHECK(camera.offset.x == 0.0f);
	CHECK(camera.offset.y == 0.0f);
}

TEST_CASE("Spark bursts last a moment and clean up after themselves", "[game][effects]")
{
	game::MazeGame maze = MakeGame();
	const Entity player = maze.world.registry.Create();
	maze.world.registry.Add<game::PlayerControlled>(player);
	maze.world.registry.Add<engine::graphics::Transform>(player, engine::graphics::Transform{.position = {16, 16}});
	const int emittersBefore = Count(maze, false);
	maze.world.events.Publish(game::PelletEaten{});
	maze.world.events.Deliver(maze.world);
	CHECK(Count(maze, false) == emittersBefore + 1);

	engine::input::Input input;
	maze.Update(kStep, input);
	input.EndUpdate();
	CHECK(Count(maze, true) > 0);

	for (int i = 0; i < 120; ++i)
	{
		maze.Update(kStep, input);
		input.EndUpdate();
	}
	CHECK(Count(maze, true) == 0);
	CHECK(Count(maze, false) == emittersBefore);
}
