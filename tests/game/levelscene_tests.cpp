#include <catch2/catch_test_macros.hpp>

#include <cstddef>

#include "components.hpp"
#include "core/json.hpp"
#include "ecs/entity.hpp"
#include "ecs/scene.hpp"
#include "ecs/states.hpp"
#include "enemysystems.hpp"
#include "gameflow.hpp"
#include "graphics/font.hpp"
#include "graphics/sprite.hpp"
#include "grid/direction.hpp"
#include "gridmovement.hpp"
#include "hud.hpp"
#include "input/input.hpp"
#include "mazegame.hpp"
#include "mazescene.hpp"
#include "scenes.hpp"
#include "stage.hpp"
#include "steering.hpp"
#include "targeting.hpp"
#include "testassets.hpp"
#include "tilemap.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;

	constexpr double kStep = 1.0 / 60.0;

	[[nodiscard]] game::TileMap SmallMaze()
	{
		game::TileMapResult result = game::ParseTileMap("#######\n"
		                                                "#P....#\n"
		                                                "#######\n"
		                                                "#E#####\n"
		                                                "#######\n");
		REQUIRE(result.map.has_value());
		return *result.map;
	}

	struct LevelGame
	{
		game::MazeGame maze{SmallMaze(), gametest::SceneAssets()};
		engine::input::Input input;

		void Update(int steps)
		{
			for (int i = 0; i < steps; ++i)
			{
				maze.Update(kStep, input);
				input.EndUpdate();
			}
		}

		template <typename T> [[nodiscard]] std::size_t Count()
		{
			std::size_t count = 0;
			maze.world.registry.Each<T>([&](Entity, const T&)
			{
				++count;
			});
			return count;
		}
	};
} // namespace

TEST_CASE("Play on a maze scene starts a game on that maze")
{
	LevelGame game;
	// What the editor does for Play: empty world, the scene loaded, then onPlay.
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());

	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	CHECK(map.Width() == 28);
	CHECK(map.Find(game::Tile::PlayerSpawn).size() == 1);

	game.Update(3);
	CHECK(gametest::StageOf(game.maze) != gametest::Stage::Title);

	// The scene's tiles are the maze: no second set was spawned beside them.
	CHECK(game.Count<game::Wall>() == map.Find(game::Tile::Wall).size());
	CHECK(game.Count<game::Pellet>() == map.Find(game::Tile::Pellet).size());
	CHECK(game.Count<game::PowerPellet>() == map.Find(game::Tile::PowerPellet).size());
	CHECK(game.Count<game::Door>() == map.Find(game::Tile::Door).size());
	CHECK(game.Count<game::PlayerControlled>() == 1);
	CHECK(game.Count<game::Enemy>() == map.Find(game::Tile::EnemySpawn).size());
	CHECK(game.maze.world.resources.Get<game::EnemyHouse>().house.has_value());

	// The HUD is the scene's, not a second one: three labels and five fields.
	CHECK(game.Count<game::HudLabel>() == 3);
	CHECK(game.Count<game::HudText>() == 5);
	CHECK(game.Count<engine::graphics::Text>() == 8);
}

TEST_CASE("the scene's maze goes away when the game returns to the title")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	game.Update(3);
	REQUIRE(game.Count<game::Wall>() > 0);

	game.maze.world.resources.Get<engine::ecs::NextState<game::Screen>>().Set(game::Screen::Title);
	game.Update(2);
	CHECK(game.Count<game::Wall>() == 0);
	CHECK(game.Count<game::MazeLayout>() == 0);
	CHECK(game.Count<game::HudText>() == 0);
	CHECK(game.Count<game::HudLabel>() == 0);
	CHECK_FALSE(game::HasSceneMaze(game.maze.world.registry));
}

TEST_CASE("a maze scene that is not valid is not adopted")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	Entity player = Entity::Null;
	game.maze.world.registry.Each<game::PlayerStart>([&](Entity entity, const game::PlayerStart&)
	{
		player = entity;
	});
	game.maze.world.registry.Destroy(player);

	CHECK(game::AdoptSceneMaze(game.maze.world).find("no player spawn") != std::string::npos);
	CHECK(game.maze.world.resources.Get<game::TileMap>().Width() == 7); // the game's own maze is kept
	CHECK_FALSE(game.maze.world.resources.Get<game::GameWorld>().fromScene);
}

TEST_CASE("scoping a scene's HUD leaves other texts alone")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	auto& registry = game.maze.world.registry;
	const Entity stray = registry.Create();
	registry.Add<engine::graphics::Text>(stray);
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	game.Update(3);

	CHECK_FALSE(registry.HasComponent<engine::ecs::DespawnOnEnter<game::Screen>>(stray));
	CHECK(game.Count<game::HudText>() == 5);
}

TEST_CASE("A scene with settings sets them on the world, and one without leaves them alone")
{
	LevelGame game;
	auto& world = game.maze.world;
	auto& scenes = world.resources.Get<game::GameScenes>();
	const auto parsed = engine::core::ParseJson(
	    R"({"format": 1, "entities": [], "settings": {"camera": {"x": 3, "y": 4, "zoom": 2}, "background": [9, 8, 7]}})");
	REQUIRE(parsed.value.has_value());
	scenes.files["lookscene"] = *parsed.value;
	scenes.files["plainscene"] = *engine::core::ParseJson(R"({"format": 1, "entities": []})").value;

	static_cast<void>(game::SpawnScene(world, "lookscene"));
	const auto* settings = world.resources.TryGet<engine::ecs::SceneSettings>();
	REQUIRE(settings != nullptr);
	REQUIRE(settings->camera.has_value());
	CHECK(settings->camera->zoom == 2);
	REQUIRE(settings->background.has_value());
	CHECK((*settings->background)[0] == 9);

	static_cast<void>(game::SpawnScene(world, "plainscene"));
	CHECK(world.resources.Get<engine::ecs::SceneSettings>().camera.has_value()); // not cleared by a scene without
}

TEST_CASE("Play from here starts the player on the chosen cell of the scene's maze")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	const std::vector<game::TilePosition> pellets = map.Find(game::Tile::Pellet);
	REQUIRE_FALSE(pellets.empty());
	const game::TilePosition target = pellets.front();
	const std::vector<game::TilePosition> oldStart = map.Find(game::Tile::PlayerSpawn);
	REQUIRE(oldStart.size() == 1);

	REQUIRE(
	    game::PlacePlayerStart(game.maze.world, static_cast<int>(target.column), static_cast<int>(target.row)).empty());
	const auto& moved = game.maze.world.resources.Get<game::TileMap>();
	REQUIRE(moved.Find(game::Tile::PlayerSpawn).size() == 1);
	CHECK(moved.Find(game::Tile::PlayerSpawn).front() == target);
	CHECK(moved.At(oldStart.front()) == game::Tile::Empty);

	game.Update(3);
	std::size_t players = 0;
	game.maze.world.registry.Each<game::PlayerControlled, game::Spawn>(
	    [&](Entity, const game::PlayerControlled&, const game::Spawn& spawn)
	{
		++players;
		CHECK(spawn.tile == target);
	});
	CHECK(players == 1);
}

TEST_CASE("Play from here refuses a wall, a door, an enemy start and a cell outside the maze")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	const game::TilePosition wall = map.Find(game::Tile::Wall).front();
	const game::TilePosition enemy = map.Find(game::Tile::EnemySpawn).front();
	CHECK_FALSE(
	    game::PlacePlayerStart(game.maze.world, static_cast<int>(wall.column), static_cast<int>(wall.row)).empty());
	CHECK_FALSE(
	    game::PlacePlayerStart(game.maze.world, static_cast<int>(enemy.column), static_cast<int>(enemy.row)).empty());
	const game::TilePosition door = map.Find(game::Tile::Door).front();
	CHECK_FALSE(
	    game::PlacePlayerStart(game.maze.world, static_cast<int>(door.column), static_cast<int>(door.row)).empty());
	CHECK_FALSE(game::PlacePlayerStart(game.maze.world, -1, 0).empty());
	CHECK_FALSE(game::PlacePlayerStart(game.maze.world, 999, 0).empty());
	CHECK(game.maze.world.resources.Get<game::TileMap>().Find(game::Tile::PlayerSpawn).size() == 1); // unchanged
}

TEST_CASE("the game draws the scene's walls as one tile layer, not a sprite each")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	game.Update(3);

	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	const std::size_t walls = map.Find(game::Tile::Wall).size();
	REQUIRE(walls > 0);
	CHECK(game.Count<game::Wall>() == walls); // still the scene's data

	std::size_t drawnWalls = 0;
	game.maze.world.registry.Each<game::Wall, engine::graphics::Sprite>(
	    [&](engine::ecs::Entity, const game::Wall&, const engine::graphics::Sprite&)
	{
		++drawnWalls;
	});
	CHECK(drawnWalls == 0);

	std::size_t layers = 0;
	std::size_t cells = 0;
	game.maze.world.registry.Each<engine::tilemap::TileLayer>(
	    [&](engine::ecs::Entity, const engine::tilemap::TileLayer& layer)
	{
		++layers;
		for (const engine::tilemap::TileId id : layer.tiles)
			if (id != engine::tilemap::kNoTile) ++cells;
	});
	CHECK(layers == 1);
	CHECK(cells == walls);

	// Adopting again (Play pressed twice) replaces the layer rather than stacking another.
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	std::size_t again = 0;
	std::size_t tilesets = 0;
	game.maze.world.registry.Each<engine::tilemap::TileLayer>(
	    [&](engine::ecs::Entity, const engine::tilemap::TileLayer&)
	{
		++again;
	});
	game.maze.world.registry.Each<engine::tilemap::Tileset>([&](engine::ecs::Entity, const engine::tilemap::Tileset&)
	{
		++tilesets;
	});
	CHECK(again == 1);
	CHECK(tilesets == 1);

	// It goes with the rest of the maze.
	game.maze.world.resources.Get<engine::ecs::NextState<game::Screen>>().Set(game::Screen::Title);
	game.Update(2);
	std::size_t left = 0;
	game.maze.world.registry.Each<engine::tilemap::TileLayer>(
	    [&](engine::ecs::Entity, const engine::tilemap::TileLayer&)
	{
		++left;
	});
	CHECK(left == 0);
}

TEST_CASE("adopting the scene's maze leaves a tile layer of the scene's own alone")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	auto& registry = game.maze.world.registry;
	const engine::ecs::Entity tileset = registry.Create();
	registry.Add<engine::tilemap::Tileset>(tileset, engine::tilemap::Tileset{});
	const engine::ecs::Entity decoration = registry.Create();
	registry.Add<engine::tilemap::TileLayer>(decoration,
	                                         engine::tilemap::TileLayer{.tileset = tileset, .tiles = {}, .layer = 3});

	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());

	CHECK(registry.IsAlive(decoration));
	CHECK(registry.IsAlive(tileset));
	std::size_t layers = 0;
	registry.Each<engine::tilemap::TileLayer>([&](engine::ecs::Entity, const engine::tilemap::TileLayer&)
	{
		++layers;
	});
	CHECK(layers == 2); // the decoration and the one wall layer
}

TEST_CASE("an eaten enemy finds its way home from every floor tile of level 1")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	const auto house = game::FindHouse(map);
	REQUIRE(house.has_value());

	std::size_t stuck = 0;
	std::size_t tried = 0;
	for (std::size_t row = 0; row < map.Height(); ++row)
	{
		for (std::size_t column = 0; column < map.Width(); ++column)
		{
			const game::TilePosition start{.column = column, .row = row};
			if (!game::IsWalkable(map.At(start))) continue;
			for (const auto heading : {engine::grid::Direction::Up, engine::grid::Direction::Right,
			                           engine::grid::Direction::Down, engine::grid::Direction::Left})
			{
				++tried;
				game::TilePosition at = start;
				auto going = heading;
				bool home = at == house->home;
				for (int step = 0; step < 2000 && !home; ++step)
				{
					const auto turn = game::SteerAlongPath(map, at, going,
					                                       game::Target{.column = static_cast<int>(house->home.column),
					                                                    .row = static_cast<int>(house->home.row)},
					                                       true);
					if (turn == engine::grid::Direction::None) break;
					going = turn;
					at = *game::Neighbour(map, at, turn);
					home = at == house->home;
				}
				if (!home)
				{
					++stuck;
					INFO("start " << column << "," << row << " heading " << static_cast<int>(heading));
					CHECK(home);
				}
			}
		}
	}
	CHECK(tried > 0);
	CHECK(stuck == 0);
}

TEST_CASE("an eaten enemy parked in the corridor below the house walks home and goes in")
{
	LevelGame game;
	REQUIRE_FALSE(game::SpawnScene(game.maze.world, "level1").empty());
	REQUIRE(game::AdoptSceneMaze(game.maze.world).empty());
	game.Update(3);
	// Past the Ready pause, so the round is running.
	for (int i = 0; i < 10 * 60 && gametest::StageOf(game.maze) != gametest::Stage::Playing; ++i)
		game.Update(1);
	REQUIRE(gametest::StageOf(game.maze) == gametest::Stage::Playing);

	auto& registry = game.maze.world.registry;
	const auto& map = game.maze.world.resources.Get<game::TileMap>();
	const auto house = game::FindHouse(map);
	REQUIRE(house.has_value());

	Entity eaten = Entity::Null;
	registry.Each<game::EnemyBrain>([&](Entity entity, const game::EnemyBrain&)
	{
		if (eaten == Entity::Null) eaten = entity;
	});
	REQUIRE(eaten != Entity::Null);

	// Where the straight-line steering used to get stuck (column 7, row 10 is the corridor under the house).
	auto& mover = registry.GetComponent<game::GridMover>(eaten);
	mover.tile = {.column = 7, .row = 10};
	mover.offset = 0.0f;
	mover.direction = engine::grid::Direction::Left;
	mover.buffered = engine::grid::Direction::None;
	REQUIRE(game::IsWalkable(map.At(mover.tile)));
	auto& brain = registry.GetComponent<game::EnemyBrain>(eaten);
	brain.state = game::EnemyState::Returning;
	brain.frightened = false;

	bool home = false;
	for (int i = 0; i < 40 * 60 && !home; ++i)
	{
		game.Update(1);
		// A caught player resets every enemy, which would look like arriving: only count a walk that finished.
		if (gametest::StageOf(game.maze) != gametest::Stage::Playing) break;
		home = registry.GetComponent<game::EnemyBrain>(eaten).state != game::EnemyState::Returning;
	}
	CHECK(home);
}
