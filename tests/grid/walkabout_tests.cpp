#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>

#include "ecs/registry.hpp"
#include "graphics/camera.hpp"
#include "graphics/camerafollow.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/interpolation.hpp"
#include "graphics/sprite.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "tilemap/tilemap.hpp"

// The v0.11.0 slice end to end, with no window: a character walks around a map of several layers, is stopped
// by walls and water, and a camera follows it inside the map while only the visible cells are drawn.
namespace
{
	using namespace engine;
	using ecs::Entity;
	using graphics::Position;
	using graphics::Transform;
	using grid::Direction;
	using tilemap::Cell;

	constexpr float kStep = 1.0f / 60.0f;
	constexpr int kSize = 20;

	struct World
	{
		ecs::Registry registry;
		Entity ground;
		Entity objects;
		Entity treeTops;
		Entity player;
		graphics::Camera camera{.logicalWidth = 640, .logicalHeight = 360};
		graphics::CameraFollowState follow;

		World()
		{
			const Entity tileset = registry.Create();
			registry.Add<tilemap::Tileset>(
			    tileset, tilemap::Tileset{.source = {0, 0, 160, 20},
			                              .tileWidth = kSize,
			                              .tileHeight = kSize,
			                              // 1 grass, 2 water, 3 wall, 4 tree trunk (solid), 5 tree top (decoration)
			                              .flags = {0, tilemap::kWater, tilemap::kSolid, tilemap::kSolid, 0}});
			ground = AddLayer(tileset, 0, true);
			objects = AddLayer(tileset, 1, true);
			treeTops = AddLayer(tileset, 3, false); // above the player, no collision
			for (int row = 0; row < 60; ++row)
				for (int column = 0; column < 80; ++column)
					Set(ground, {column, row}, 1);

			player = registry.Create();
			registry.Add<Transform>(player, Position{});
			registry.Add<graphics::Interpolation>(player, graphics::Interpolation{});
			registry.Add<graphics::Sprite>(player, graphics::Sprite{.source = {0, 20, 20, 20}, .layer = 2});
			registry.Add<grid::GridActor>(player, grid::GridActor{.column = 2, .row = 2});
		}

		Entity AddLayer(Entity tileset, std::uint8_t drawLayer, bool properties)
		{
			const Entity entity = registry.Create();
			registry.Add<Transform>(entity, Position{});
			tilemap::TileLayer layer{
			    .tileset = tileset, .tiles = {}, .layer = drawLayer, .tint = {}, .properties = properties};
			tilemap::ResizeLayer(layer, 80, 60);
			registry.Add<tilemap::TileLayer>(entity, std::move(layer));
			return entity;
		}

		void Set(Entity layer, Cell cell, tilemap::TileId id)
		{
			tilemap::SetTile(registry.GetComponent<tilemap::TileLayer>(layer), cell, id);
		}

		grid::GridActor& Actor() { return registry.GetComponent<grid::GridActor>(player); }
		grid::GridMotion Motion() { return grid::MotionOf(registry, player); }

		void Walk(Direction direction, int updates)
		{
			for (int i = 0; i < updates; ++i)
			{
				grid::Request(registry, player, direction);
				grid::UpdateGridActors(registry, kStep);
				const auto grid = tilemap::FindMapGrid(registry);
				graphics::FollowCamera(camera, follow, grid::ActorCentre(*grid, Actor(), Motion()), tilemap::MapBounds(registry),
				                       {}, kStep);
			}
		}
	};
} // namespace

TEST_CASE("A character walks a multi-layer map, stopped by walls and water, with a following camera",
          "[grid][walkabout]")
{
	World world;
	world.Set(world.objects, {6, 2}, 4);  // a tree trunk three cells east
	world.Set(world.treeTops, {6, 1}, 5); // its top, drawn over the player
	world.Set(world.ground, {3, 6}, 2);   // a pond south of the start
	world.Set(world.objects, {2, 4}, 3);  // a wall south

	// East: walks 3 cells (2 -> 5) and bumps the trunk at 6.
	world.Walk(Direction::Right, 60);
	CHECK(world.Actor().column == 5);
	CHECK(world.Motion().bumped);

	// South: the wall is at (2, 4), but the player is at column 5, so it walks; the pond at (3, 6) is not in its way.
	world.Walk(Direction::Down, 50); // 3.3 cells: the fourth step finishes after the key is let go
	world.Walk(Direction::None, 20);
	CHECK(world.Actor().row == 6);
	CHECK(world.Actor().column == 5);

	// West along row 6: the pond at column 3 stops it at column 4.
	world.Walk(Direction::Left, 120);
	CHECK(world.Actor().column == 4);
	CHECK(world.Motion().bumped);

	// The camera is at the top-left corner of the map, because the map clamps it, and the player is on screen.
	CHECK(world.camera.position.x == 0.0f);
	CHECK(world.camera.position.y == 0.0f);
}

TEST_CASE("The camera follows the character across a big map and stays inside it", "[grid][walkabout]")
{
	World world;
	world.Walk(Direction::Right, 60 * 20); // 20 s at 4 cells per second: 80 cells, the map is 80 wide
	CHECK(world.Actor().column == 79);
	// Map 1600 px wide, view 640: the view stops 640 px before the right edge.
	CHECK(world.camera.position.x == 960.0f);
	// The player is drawn inside the view.
	const auto grid = tilemap::FindMapGrid(world.registry);
	const Position screen = world.camera.WorldToScreen(grid::ActorCentre(*grid, world.Actor(), world.Motion()));
	CHECK(screen.x > 0.0f);
	CHECK(screen.x < 640.0f);

	graphics::DrawBatch batch;
	graphics::BatchSettings settings{.camera = world.camera, .atlasWidth = 256, .atlasHeight = 256};
	batch.Build(world.registry, settings);
	// 32 x 18 cells of ground, and the player's sprite; the other two layers are empty here.
	CHECK(batch.ItemCount() == 32 * 18 + 1);
}

TEST_CASE("Tile layers on different draw layers sandwich the player", "[grid][walkabout]")
{
	World world;
	world.Set(world.objects, {2, 2}, 4);          // layer 1, under the player (layer 2)
	world.Set(world.treeTops, {2, 2}, 5);         // layer 3, over it
	grid::UpdateGridActors(world.registry, 0.0f); // puts the player's Transform on its cell
	graphics::DrawBatch batch;
	graphics::BatchSettings settings{.camera = world.camera, .atlasWidth = 256, .atlasHeight = 256};
	batch.Build(world.registry, settings);

	// Look at the three items at the player's cell (40, 40): tile 4 (u = 60), the player (u = 0, v = 20), tile 5 (u =
	// 80).
	std::optional<std::size_t> trunk;
	std::optional<std::size_t> player;
	std::optional<std::size_t> top;
	const auto vertices = batch.Vertices();
	for (std::size_t i = 0; i + 3 < vertices.size(); i += 4)
	{
		if (vertices[i].position.x != 40.0f || vertices[i].position.y != 40.0f) continue;
		const float u = vertices[i].uv.x * 256.0f;
		const float v = vertices[i].uv.y * 256.0f;
		if (u == 60.0f && v == 0.0f)
			trunk = i;
		else if (u == 0.0f && v == 20.0f)
			player = i;
		else if (u == 80.0f && v == 0.0f)
			top = i;
	}
	REQUIRE(trunk.has_value());
	REQUIRE(player.has_value());
	REQUIRE(top.has_value());
	CHECK(*trunk < *player);
	CHECK(*player < *top);
}
