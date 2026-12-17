#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>

#include "ecs/hierarchy.hpp"
#include "ecs/scene.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/world.hpp"
#include "graphics/interpolation.hpp"
#include "graphics/screenfade.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "maps/maps.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using namespace engine;
	using ecs::Entity;
	using grid::Direction;
	using maps::MapOwner;
	using maps::Persistent;

	constexpr float kStep = 1.0f / 60.0f;
	constexpr int kTile = 16;

	// Builds a 6 x 6 map of grass named `name`, with a tileset, its entities owned by the map.
	void BuildMap(ecs::Registry& registry, const std::string& name)
	{
		const Entity tileset = registry.Create();
		registry.Add<tilemap::Tileset>(
		    tileset, tilemap::Tileset{.source = {0, 0, 32, 16}, .tileWidth = kTile, .tileHeight = kTile, .flags = {0, tilemap::kSolid}});
		registry.Add<MapOwner>(tileset, MapOwner{name});
		const Entity layer = registry.Create();
		registry.Add<graphics::Transform>(layer, graphics::Position{});
		tilemap::TileLayer tiles{.tileset = tileset, .tiles = {}, .properties = true};
		tilemap::ResizeLayer(tiles, 6, 6);
		for (int row = 0; row < 6; ++row)
			for (int column = 0; column < 6; ++column)
				tilemap::SetTile(tiles, {column, row}, 1);
		registry.Add<tilemap::TileLayer>(layer, std::move(tiles));
		registry.Add<MapOwner>(layer, MapOwner{name});
	}

	std::size_t Count(ecs::Registry& registry)
	{
		std::size_t count = 0;
		registry.Each<MapOwner>([&](Entity, const MapOwner&) { ++count; });
		return count;
	}
} // namespace

TEST_CASE("DespawnMap removes only that map's entities and keeps persistent ones", "[maps]")
{
	ecs::Registry registry;
	BuildMap(registry, "town");
	BuildMap(registry, "cave");
	const Entity player = registry.Create();
	registry.Add<MapOwner>(player, MapOwner{"town"});
	registry.Add<Persistent>(player, Persistent{});
	const Entity follower = registry.Create();
	registry.Add<ecs::Parent>(follower, ecs::Parent{player});
	registry.Add<MapOwner>(follower, MapOwner{"town"});
	const Entity unowned = registry.Create();

	CHECK(maps::DespawnMap(registry, "town") == 2); // the town's tileset and layer
	CHECK(registry.IsAlive(player));
	CHECK(registry.IsAlive(follower)); // under a persistent parent
	CHECK(registry.IsAlive(unowned));
	CHECK(Count(registry) == 4); // the cave's two, the player and the follower
	CHECK(maps::DespawnMap(registry, "nowhere") == 0);
}

TEST_CASE("Children of a despawned entity go with it, and persistent children stay", "[maps]")
{
	ecs::Registry registry;
	const Entity parent = registry.Create();
	registry.Add<MapOwner>(parent, MapOwner{"town"});
	const Entity plain = registry.Create();
	registry.Add<ecs::Parent>(plain, ecs::Parent{parent});
	const Entity kept = registry.Create();
	registry.Add<ecs::Parent>(kept, ecs::Parent{parent});
	registry.Add<Persistent>(kept, Persistent{});

	maps::DespawnMap(registry, "town");
	CHECK_FALSE(registry.IsAlive(parent));
	CHECK_FALSE(registry.IsAlive(plain));
	CHECK(registry.IsAlive(kept));
}

TEST_CASE("A persistent child of a despawned parent is kept with its own children, and detached", "[maps]")
{
	ecs::Registry registry;
	const Entity parent = registry.Create();
	registry.Add<MapOwner>(parent, MapOwner{"town"});
	const Entity child = registry.Create();
	registry.Add<ecs::Parent>(child, ecs::Parent{parent});
	registry.Add<Persistent>(child, Persistent{});
	const Entity grandchild = registry.Create();
	registry.Add<ecs::Parent>(grandchild, ecs::Parent{child});

	maps::DespawnMap(registry, "town");
	CHECK_FALSE(registry.IsAlive(parent));
	CHECK(registry.IsAlive(child));
	CHECK(registry.IsAlive(grandchild));
	CHECK_FALSE(registry.HasComponent<ecs::Parent>(child)); // no dangling parent
	CHECK(registry.HasComponent<ecs::Parent>(grandchild));  // still under the kept child
}

TEST_CASE("DespawnAllMaps clears every owned entity but not persistent or unowned ones", "[maps]")
{
	ecs::Registry registry;
	BuildMap(registry, "a");
	BuildMap(registry, "b");
	const Entity player = registry.Create();
	registry.Add<MapOwner>(player, MapOwner{"a"});
	registry.Add<Persistent>(player, Persistent{});
	CHECK(maps::DespawnAllMaps(registry) == 4);
	CHECK(registry.IsAlive(player));
}

TEST_CASE("Spawn points and targets resolve to a cell and facing", "[maps]")
{
	ecs::Registry registry;
	const Entity spawn = registry.Create();
	registry.Add<maps::SpawnPoint>(spawn, maps::SpawnPoint{"door", 3, 4, Direction::Up});

	const maps::SpawnCell named = maps::ResolveTarget(
	    registry, {.map = "x", .column = 0, .row = 0, .facing = Direction::Left, .spawn = "door"});
	CHECK(named.column == 3);
	CHECK(named.row == 4);
	CHECK(named.facing == Direction::Up);

	const maps::SpawnCell plain =
	    maps::ResolveTarget(registry, {.map = "x", .column = 1, .row = 2, .facing = Direction::Left, .spawn = {}});
	CHECK(plain.column == 1);
	CHECK(plain.facing == Direction::Left);

	const maps::SpawnCell missing = maps::ResolveTarget(
	    registry, {.map = "x", .column = 1, .row = 2, .facing = Direction::Right, .spawn = "nope"});
	CHECK(missing.column == 1); // an unknown spawn falls back to the cell
	CHECK(maps::FindSpawn(registry, "nope") == std::nullopt);
}

TEST_CASE("PlaceActor stands the actor on the target cell and draws it there at once", "[maps]")
{
	ecs::Registry registry;
	BuildMap(registry, "town");
	const Entity player = registry.Create();
	registry.Add<graphics::Transform>(player, graphics::Position{});
	registry.Add<graphics::Interpolation>(player, graphics::Interpolation{.previous = {0, 0}, .hasPrevious = true});
	registry.Add<grid::GridActor>(player, grid::GridActor{.column = 1, .row = 1});
	grid::Request(registry.GetComponent<grid::GridActor>(player), Direction::Right);
	grid::UpdateGridActors(registry, kStep); // mid step

	maps::PlaceActor(registry, player, {.map = "town", .column = 4, .row = 2, .facing = Direction::Up, .spawn = {}});
	const auto& actor = registry.GetComponent<grid::GridActor>(player);
	CHECK(actor.column == 4);
	CHECK(actor.row == 2);
	CHECK(actor.facing == Direction::Up);
	CHECK(actor.stepping == Direction::None);
	const auto& transform = registry.GetComponent<graphics::Transform>(player);
	CHECK(transform.position.x == 4.0f * kTile);
	CHECK(transform.position.y == 2.0f * kTile);
	CHECK_FALSE(registry.GetComponent<graphics::Interpolation>(player).hasPrevious);

	// Another actor with a request waiting is not disturbed by the placement.
	const Entity npc = registry.Create();
	registry.Add<graphics::Transform>(npc, graphics::Position{});
	registry.Add<grid::GridActor>(npc, grid::GridActor{.column = 0, .row = 0});
	grid::Request(registry.GetComponent<grid::GridActor>(npc), Direction::Down);
	maps::PlaceActor(registry, player, {.map = "town", .column = 2, .row = 2, .facing = Direction::Left, .spawn = {}});
	CHECK(registry.GetComponent<grid::GridActor>(npc).wanted == Direction::Down);

	maps::PlaceActor(registry, registry.Create(), {}); // no GridActor: nothing happens
}

namespace
{
	// A world with the town loaded, the player standing next to a warp to the cave, and the transition wired up.
	struct Game
	{
		ecs::World world;
		Entity player;
		int loads = 0;
		std::string current = "town";

		Game()
		{
			BuildMap(world.registry, "town");
			player = world.registry.Create();
			world.registry.Add<graphics::Transform>(player, graphics::Position{});
			world.registry.Add<grid::GridActor>(player, grid::GridActor{.column = 1, .row = 1});
			world.registry.Add<maps::WarpTrigger>(player, maps::WarpTrigger{});
			world.registry.Add<Persistent>(player, Persistent{});

			const Entity door = world.registry.Create();
			world.registry.Add<maps::Warp>(door, maps::Warp{.column = 2,
			                                                .row = 1,
			                                                .toMap = "cave",
			                                                .toColumn = 0,
			                                                .toRow = 0,
			                                                .toFacing = Direction::Up,
			                                                .toSpawn = "entrance"});
			world.registry.Add<MapOwner>(door, MapOwner{"town"});

			world.resources.Emplace<graphics::ScreenFade>();
			auto& transition = world.resources.Emplace<maps::MapTransition>();
			transition.fadeOutSeconds = 0.1f;
			transition.fadeInSeconds = 0.1f;
			transition.load = [this](ecs::World& w, const maps::WarpTarget& target)
			{
				++loads;
				maps::DespawnMap(w.registry, current);
				BuildMap(w.registry, target.map);
				const Entity entrance = w.registry.Create();
				w.registry.Add<maps::SpawnPoint>(entrance, maps::SpawnPoint{"entrance", 3, 3, Direction::Left});
				w.registry.Add<MapOwner>(entrance, MapOwner{target.map});
				current = target.map;
				maps::PlaceActor(w.registry, player, target);
			};
		}

		// One fixed update: input, movement, warps, the transition.
		void Update(Direction wanted)
		{
			const ecs::FrameContext context{.dt = kStep};
			if (!world.resources.Get<maps::MapTransition>().Busy())
				grid::Request(world.registry.GetComponent<grid::GridActor>(player), wanted);
			grid::GridActorSystem(world, context);
			maps::WarpSystem(world, context);
			maps::MapTransitionSystem(world, context);
		}
	};
} // namespace

TEST_CASE("Stepping onto a warp fades out, swaps the maps while covered, and fades back in", "[maps]")
{
	Game game;
	const auto& fade = game.world.resources.Get<graphics::ScreenFade>();
	const auto& transition = game.world.resources.Get<maps::MapTransition>();

	// Walk east one cell onto the warp at column 2.
	int updates = 0;
	while (!transition.Busy() && updates++ < 60)
		game.Update(Direction::Right);
	REQUIRE(transition.Busy());
	CHECK(game.loads == 0);

	// During the fade the player keeps asking to move, but input is ignored and nothing loads early.
	bool sawCovered = false;
	for (int i = 0; i < 60 && transition.Busy(); ++i)
	{
		game.Update(Direction::Right);
		if (fade.IsCovered()) sawCovered = true;
	}
	CHECK_FALSE(transition.Busy());
	CHECK(game.loads == 1);
	CHECK(fade.IsClear());
	CHECK(game.current == "cave");

	// The town is gone, the cave is there, the player came through and stands on the cave's spawn point.
	CHECK(game.world.registry.IsAlive(game.player));
	const auto& actor = game.world.registry.GetComponent<grid::GridActor>(game.player);
	CHECK(actor.column == 3);
	CHECK(actor.row == 3);
	CHECK(actor.facing == Direction::Left);
	std::size_t town = 0;
	std::size_t cave = 0;
	game.world.registry.Each<MapOwner>(
	    [&](Entity, const MapOwner& owner)
	    {
		    town += owner.map == "town";
		    cave += owner.map == "cave";
	    });
	CHECK(town == 0);
	CHECK(cave == 3);
	(void)sawCovered;
}

TEST_CASE("A transition runs once and ignores a second request while busy", "[maps]")
{
	maps::MapTransition transition;
	CHECK(transition.Request({.map = "a", .column = 0, .row = 0, .facing = Direction::Down, .spawn = {}}));
	CHECK_FALSE(transition.Request({.map = "b", .column = 0, .row = 0, .facing = Direction::Down, .spawn = {}}));
	CHECK(transition.Busy());
}

TEST_CASE("A zero length fade still loads and finishes", "[maps]")
{
	ecs::World world;
	graphics::ScreenFade fade;
	maps::MapTransition transition;
	transition.fadeOutSeconds = 0;
	transition.fadeInSeconds = 0;
	int loads = 0;
	transition.load = [&](ecs::World&, const maps::WarpTarget&) { ++loads; };
	transition.Request({.map = "a", .column = 0, .row = 0, .facing = Direction::Down, .spawn = {}});
	transition.Update(world, fade, kStep);
	CHECK(loads == 1);
	CHECK(fade.IsClear());
	CHECK_FALSE(transition.Busy());
}

TEST_CASE("A transition with no load function still completes", "[maps]")
{
	ecs::World world;
	graphics::ScreenFade fade;
	maps::MapTransition transition;
	transition.fadeOutSeconds = 0.05f;
	transition.fadeInSeconds = 0.05f;
	transition.Request({.map = "a", .column = 0, .row = 0, .facing = Direction::Down, .spawn = {}});
	for (int i = 0; i < 30 && transition.Busy(); ++i)
		transition.Update(world, fade, kStep);
	CHECK_FALSE(transition.Busy());
	CHECK(fade.IsClear());
}

TEST_CASE("Without a ScreenFade the change happens at once instead of hanging", "[maps]")
{
	ecs::World world;
	auto& transition = world.resources.Emplace<maps::MapTransition>();
	int loads = 0;
	transition.load = [&](ecs::World&, const maps::WarpTarget&) { ++loads; };
	transition.Request({.map = "a", .column = 0, .row = 0, .facing = Direction::Down, .spawn = {}});
	maps::MapTransitionSystem(world, ecs::FrameContext{.dt = kStep});
	CHECK(loads == 1);
	CHECK_FALSE(transition.Busy());
}

TEST_CASE("Only a WarpTrigger actor that has arrived takes a warp", "[maps]")
{
	ecs::Registry registry;
	const Entity door = registry.Create();
	registry.Add<maps::Warp>(door, maps::Warp{.column = 2, .row = 2, .toMap = "x", .toColumn = 0, .toRow = 0, .toFacing = Direction::Down, .toSpawn = {}});

	const Entity npc = registry.Create();
	registry.Add<grid::GridActor>(npc, grid::GridActor{.column = 2, .row = 2});
	registry.GetComponent<grid::GridActor>(npc).arrived = true;
	CHECK_FALSE(maps::ArrivedWarp(registry).has_value()); // not a WarpTrigger

	const Entity player = registry.Create();
	registry.Add<grid::GridActor>(player, grid::GridActor{.column = 2, .row = 2});
	registry.Add<maps::WarpTrigger>(player, maps::WarpTrigger{});
	CHECK_FALSE(maps::ArrivedWarp(registry).has_value()); // standing there, not arrived

	registry.GetComponent<grid::GridActor>(player).arrived = true;
	REQUIRE(maps::ArrivedWarp(registry).has_value());
	CHECK(maps::ArrivedWarp(registry)->map == "x");

	registry.GetComponent<grid::GridActor>(player).column = 1; // arrived somewhere else
	CHECK_FALSE(maps::ArrivedWarp(registry).has_value());
}

TEST_CASE("The map components save and load in scenes", "[maps][scene]")
{
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	ecs::Registry registry;
	const Entity door = registry.Create();
	registry.Add<maps::Warp>(door, maps::Warp{.column = 2,
	                                          .row = 1,
	                                          .toMap = "cave",
	                                          .toColumn = 4,
	                                          .toRow = 5,
	                                          .toFacing = Direction::Left,
	                                          .toSpawn = "entrance"});
	registry.Add<MapOwner>(door, MapOwner{"town"});
	registry.Add<maps::SpawnPoint>(door, maps::SpawnPoint{"gate", 1, 2, Direction::Up});

	ecs::Issues issues;
	const auto json = ecs::SaveScene(registry, types, issues);
	REQUIRE(issues.Ok());
	ecs::Registry loaded;
	const auto result = ecs::LoadScene(loaded, types, json);
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 1);
	const auto& warp = loaded.GetComponent<maps::Warp>(result.entities[0]);
	CHECK(warp.toMap == "cave");
	CHECK(warp.toFacing == Direction::Left);
	CHECK(warp.toSpawn == "entrance");
	CHECK(loaded.GetComponent<MapOwner>(result.entities[0]).map == "town");
	CHECK(loaded.GetComponent<maps::SpawnPoint>(result.entities[0]).facing == Direction::Up);
}

namespace
{
	// A scene file with two spawn points and a Warp, one entity that already has a MapOwner, and an unknown component
	// (a warning).
	std::filesystem::path WriteTownScene()
	{
		const auto folder = std::filesystem::temp_directory_path() / "ecs_engine_maps_tests";
		std::filesystem::create_directories(folder);
		const auto file = folder / "town.scene.json";
		std::ofstream out(file, std::ios::trunc);
		out << R"({"format": 1, "entities": [
		  {"id": 1, "components": {"SpawnPoint": {"name": "gate", "column": 3, "row": 4, "facing": "Up"}}},
		  {"id": 2, "components": {"SpawnPoint": {"name": "home", "column": 1, "row": 1}, "NotAComponent": {}}},
		  {"id": 3, "components": {"MapOwner": {"map": "elsewhere"}}}
		]})";
		return file;
	}
} // namespace

TEST_CASE("LoadMapScene tags what it loads and keeps an existing owner", "[maps][scene]")
{
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	ecs::Registry registry;
	const auto result = maps::LoadMapScene(registry, types, WriteTownScene(), "town");
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 3);
	CHECK_FALSE(result.issues.warnings.empty()); // the unknown component is reported, not dropped
	CHECK(registry.GetComponent<MapOwner>(result.entities[0]).map == "town");
	CHECK(registry.GetComponent<MapOwner>(result.entities[1]).map == "town");
	CHECK(registry.GetComponent<MapOwner>(result.entities[2]).map == "elsewhere");

	CHECK(maps::DespawnMap(registry, "town") == 2);
}

TEST_CASE("A scene that fails to load creates and tags nothing", "[maps][scene]")
{
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	ecs::Registry registry;
	const auto result = maps::LoadMapScene(registry, types, "no/such/file.scene.json", "town");
	CHECK_FALSE(result.Ok());
	CHECK(result.entities.empty());
	CHECK(Count(registry) == 0);
}

TEST_CASE("FirstSpawn is the first spawn point in the registry, and PlaceActor takes its cell", "[maps]")
{
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	ecs::Registry registry;
	CHECK_FALSE(maps::FirstSpawn(registry).has_value());

	(void)maps::LoadMapScene(registry, types, WriteTownScene(), "town");
	const auto first = maps::FirstSpawn(registry);
	REQUIRE(first.has_value());
	CHECK(first->column == 3);
	CHECK(first->row == 4);
	CHECK(first->facing == Direction::Up);

	const Entity player = registry.Create();
	registry.Add<grid::GridActor>(player, grid::GridActor{});
	maps::PlaceActorAt(registry, player, *first);
	const auto& actor = registry.GetComponent<grid::GridActor>(player);
	CHECK(actor.column == 3);
	CHECK(actor.row == 4);
	CHECK(actor.facing == Direction::Up);
}
