#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "ecs/enginecomponents.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/typeregistry.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	using engine::graphics::Position;
	using engine::graphics::Transform;
	using namespace engine::grid;
	using namespace engine::tilemap;

	constexpr float kStep = 1.0f / 60.0f;

	// A 5 x 4 map of 20 px cells at (100, 50). The tileset: tile 1 floor, 2 wall, 3 water, 4 ledge you hop
	// down, 5 floor with a game flag.
	struct Map
	{
		Registry registry;
		Entity layer;

		Map()
		{
			const Entity tileset = registry.Create();
			registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, 100, 20},
			                                       .tileWidth = 20,
			                                       .tileHeight = 20,
			                                       .flags = {0, kSolid, kWater, kOneWayDown, kFirstGameFlag}});
			layer = registry.Create();
			registry.Add<Transform>(layer, Position{100.0f, 50.0f});
			TileLayer tiles{.tileset = tileset, .tiles = {}};
			ResizeLayer(tiles, 5, 4);
			for (int row = 0; row < 4; ++row)
				for (int column = 0; column < 5; ++column)
					SetTile(tiles, {column, row}, 1);
			registry.Add<TileLayer>(layer, std::move(tiles));
		}

		void Put(Cell cell, TileId id) { SetTile(registry.GetComponent<TileLayer>(layer), cell, id); }

		Entity AddActor(int column, int row)
		{
			const Entity entity = registry.Create();
			registry.Add<Transform>(entity, Position{});
			registry.Add<GridActor>(entity, GridActor{.column = column, .row = row});
			return entity;
		}

		GridActor& Actor(Entity entity) { return registry.GetComponent<GridActor>(entity); }
		// The actor's GridMotion, which Request and UpdateGridActors add (a standing one if there is none yet).
		GridMotion& Motion(Entity entity)
		{
			if (!registry.HasComponent<GridMotion>(entity)) registry.Add<GridMotion>(entity, GridMotion{});
			return registry.GetComponent<GridMotion>(entity);
		}

		// Holds direction for the given number of 1/60 s updates.
		void Hold(Entity entity, Direction direction, int updates, bool run = false)
		{
			for (int i = 0; i < updates; ++i)
			{
				Request(registry, entity, direction, run);
				UpdateGridActors(registry, kStep);
			}
		}
	};
} // namespace

TEST_CASE("Neighbour and the cell in front follow the facing", "[grid][actor]")
{
	CHECK(Neighbour({2, 2}, Direction::Up) == Cell{2, 1});
	CHECK(Neighbour({2, 2}, Direction::Down) == Cell{2, 3});
	CHECK(Neighbour({2, 2}, Direction::Left) == Cell{1, 2});
	CHECK(Neighbour({2, 2}, Direction::Right) == Cell{3, 2});
	CHECK(Neighbour({2, 2}, Direction::None) == Cell{2, 2});
	CHECK(CellInFront(GridActor{.column = 1, .row = 1, .facing = Direction::Right}, GridMotion{}) == Cell{2, 1});
}

TEST_CASE("An actor placed on a cell sits at that cell's top-left", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(2, 1);
	UpdateGridActors(map.registry, kStep);
	CHECK(map.registry.GetComponent<Transform>(actor).position.x == 140.0f);
	CHECK(map.registry.GetComponent<Transform>(actor).position.y == 70.0f);
}

TEST_CASE("A held direction walks one cell in speed's time, and a tap still finishes the cell", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	map.Actor(actor).speed = 4.0f; // 15 updates per cell
	map.Hold(actor, Direction::Right, 1);
	CHECK(map.Motion(actor).stepping == Direction::Right);
	CHECK(map.Actor(actor).column == 0);
	CHECK(map.registry.GetComponent<Transform>(actor).position.x > 100.0f);

	map.Hold(actor, Direction::None, 14); // let go: it still completes the step it began
	CHECK(map.Actor(actor).column == 1);
	CHECK(map.Motion(actor).stepping == Direction::None);
	CHECK(map.Motion(actor).arrived);
	CHECK(map.registry.GetComponent<Transform>(actor).position.x == 120.0f);

	map.Hold(actor, Direction::None, 1);
	CHECK_FALSE(map.Motion(actor).arrived);
	CHECK(map.Actor(actor).column == 1);
}

TEST_CASE("Holding a direction chains steps without losing time", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	map.Actor(actor).speed = 3.0f;
	map.Hold(actor, Direction::Right, 60); // one second at 3 cells per second
	CHECK(map.Actor(actor).column == 3);
	CHECK(map.Motion(actor).progress == Catch::Approx(0.0f).margin(0.001));
}

TEST_CASE("The same time in one call or many ends in the same place", "[grid][actor]")
{
	Map one;
	Map many;
	const Entity a = one.AddActor(0, 0);
	const Entity b = many.AddActor(0, 0);
	Request(one.registry, a, Direction::Right);
	UpdateGridActors(one.registry, 0.5f);
	many.Hold(b, Direction::Right, 30);
	CHECK(one.Actor(a).column == many.Actor(b).column);
	CHECK(one.Motion(a).progress == Catch::Approx(many.Motion(b).progress).margin(0.001));
}

TEST_CASE("Running uses the run speed", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	map.Hold(actor, Direction::Down, 30, true); // 0.5 s at 8 cells per second
	CHECK(map.Actor(actor).row == 3);           // the map has 4 rows, so it stops at the edge
}

TEST_CASE("A solid tile stops the step, turns the actor and reports a bump", "[grid][actor]")
{
	Map map;
	map.Put({1, 0}, 2);
	const Entity actor = map.AddActor(0, 0);
	map.Actor(actor).facing = Direction::Down;
	map.Hold(actor, Direction::Right, 1);
	CHECK(map.Actor(actor).facing == Direction::Right);
	CHECK(map.Motion(actor).bumped);
	CHECK(map.Motion(actor).stepping == Direction::None);
	CHECK(map.Actor(actor).column == 0);
	CHECK(map.Motion(actor).arrived == false);
}

TEST_CASE("The edge of the map is a wall", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	map.Hold(actor, Direction::Up, 1);
	CHECK(map.Motion(actor).bumped);
	map.Hold(actor, Direction::Left, 1);
	CHECK(map.Motion(actor).bumped);
	CHECK(map.Actor(actor).row == 0);
}

TEST_CASE("Water blocks unless the actor does not list it", "[grid][actor]")
{
	Map map;
	map.Put({1, 0}, 3);
	const Entity walker = map.AddActor(0, 0);
	map.Hold(walker, Direction::Right, 1);
	CHECK(map.Motion(walker).bumped);

	const Entity swimmer = map.AddActor(0, 1);
	map.Put({1, 1}, 3);
	map.Actor(swimmer).blockedBy = kSolid;
	map.Hold(swimmer, Direction::Right, 1);
	CHECK_FALSE(map.Motion(swimmer).bumped);
	CHECK(map.Motion(swimmer).stepping == Direction::Right);
}

TEST_CASE("A one-way cell is entered only the way it allows", "[grid][actor]")
{
	Map map;
	map.Put({2, 1}, 4); // ledge: enter moving down
	const Entity above = map.AddActor(2, 0);
	map.Hold(above, Direction::Down, 1);
	CHECK_FALSE(map.Motion(above).bumped);

	const Entity side = map.AddActor(1, 1);
	map.Hold(side, Direction::Right, 1);
	CHECK(map.Motion(side).bumped);

	const Entity below = map.AddActor(2, 2);
	map.Hold(below, Direction::Up, 1);
	CHECK(map.Motion(below).bumped);
}

TEST_CASE("A game's own flag does not block", "[grid][actor]")
{
	Map map;
	map.Put({1, 0}, 5);
	const Entity actor = map.AddActor(0, 0);
	map.Hold(actor, Direction::Right, 1);
	CHECK_FALSE(map.Motion(actor).bumped);
	CHECK((CellFlags(map.registry, {1, 0}) & kFirstGameFlag) != 0);
}

TEST_CASE("Solid actors block each other, standing or stepping in", "[grid][actor]")
{
	Map map;
	const Entity walker = map.AddActor(0, 0);
	const Entity standing = map.AddActor(1, 0);
	map.Hold(walker, Direction::Right, 1);
	CHECK(map.Motion(walker).bumped);
	CHECK(ActorAt(map.registry, {1, 0}) == standing);

	// Two actors that ask for the same empty cell: the first to be updated gets it.
	const Entity left = map.AddActor(3, 3);
	const Entity right = map.AddActor(1, 3);
	Request(map.registry, left, Direction::Left);
	Request(map.registry, right, Direction::Right);
	UpdateGridActors(map.registry, kStep);
	CHECK(map.Motion(left).bumped != map.Motion(right).bumped);
}

TEST_CASE("A non-solid actor can be walked through", "[grid][actor]")
{
	Map map;
	const Entity walker = map.AddActor(0, 0);
	const Entity ghost = map.AddActor(1, 0);
	map.Actor(ghost).solid = false;
	map.Hold(walker, Direction::Right, 1);
	CHECK_FALSE(map.Motion(walker).bumped);
}

TEST_CASE("The cell in front moves on while stepping", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	map.Hold(actor, Direction::Right, 1);
	CHECK(CellInFront(map.Actor(actor), map.Motion(actor)) == Cell{2, 0});
	map.Hold(actor, Direction::None, 20);
	CHECK(CellInFront(map.Actor(actor), map.Motion(actor)) == Cell{2, 0});
}

TEST_CASE("Without a map nothing moves and nothing breaks", "[grid][actor]")
{
	Registry registry;
	const Entity entity = registry.Create();
	registry.Add<Transform>(entity, Position{5.0f, 5.0f});
	registry.Add<GridActor>(entity, GridActor{});
	Request(registry, entity, Direction::Right);
	UpdateGridActors(registry, kStep);
	CHECK(registry.GetComponent<GridMotion>(entity).bumped);
	CHECK(registry.GetComponent<Transform>(entity).position.x == 5.0f);
}

TEST_CASE("The tile size comes from the tileset", "[grid][actor]")
{
	Map map;
	map.registry.GetComponent<Tileset>(map.registry.GetComponent<TileLayer>(map.layer).tileset).tileWidth = 16;
	map.registry.GetComponent<Tileset>(map.registry.GetComponent<TileLayer>(map.layer).tileset).tileHeight = 16;
	const Entity actor = map.AddActor(2, 1);
	UpdateGridActors(map.registry, kStep);
	CHECK(map.registry.GetComponent<Transform>(actor).position.x == 132.0f);
	CHECK(map.registry.GetComponent<Transform>(actor).position.y == 66.0f);
}

TEST_CASE("A grid actor's settings survive a scene round trip", "[grid][actor][scene]")
{
	engine::ecs::TypeRegistry types;
	engine::ecs::RegisterEngineComponents(types);
	Registry registry;
	const Entity entity = registry.Create();
	registry.Add<GridActor>(entity,
	                        GridActor{.column = 3, .row = 2, .facing = Direction::Left, .speed = 5.0f, .solid = false});
	engine::ecs::Issues issues;
	const auto scene = engine::ecs::SaveScene(registry, types, issues);
	REQUIRE(issues.Ok());
	Registry loaded;
	const auto result = engine::ecs::LoadScene(loaded, types, scene);
	REQUIRE(result.Ok());
	const auto& actor = loaded.GetComponent<GridActor>(result.entities[0]);
	CHECK(actor.column == 3);
	CHECK(actor.row == 2);
	CHECK(actor.facing == Direction::Left);
	CHECK(actor.speed == 5.0f);
	CHECK_FALSE(actor.solid);
	CHECK(actor.blockedBy == (kSolid | kWater));
}

TEST_CASE("A negative frame time moves nothing backwards", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	Request(map.registry, actor, Direction::Right);
	UpdateGridActors(map.registry, -1.0f);
	CHECK(map.Motion(actor).progress >= 0.0f);
	CHECK(map.Actor(actor).column == 0);
}

TEST_CASE("A huge frame stops at the wall, and a huge frame on a long map is capped", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(0, 0);
	Request(map.registry, actor, Direction::Right);
	UpdateGridActors(map.registry, 10.0f);
	CHECK(map.Actor(actor).column == 4);
	CHECK(map.Motion(actor).bumped);

	// A map of 40 columns: 10 s at 4 cells per second would be 40 cells, but one update finishes at most 8 steps.
	auto& layer = map.registry.GetComponent<TileLayer>(map.layer);
	ResizeLayer(layer, 40, 4);
	for (int column = 0; column < 40; ++column)
		SetTile(layer, {column, 0}, 1);
	const Entity runner = map.AddActor(0, 0);
	map.registry.GetComponent<GridActor>(actor).solid = false;
	Request(map.registry, runner, Direction::Right);
	UpdateGridActors(map.registry, 10.0f);
	CHECK(map.Actor(runner).column <= 8);
	CHECK(map.Actor(runner).column >= 1);
}

TEST_CASE("GridMotion is added by Request, and an actor that never moved counts as standing", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(1, 1);
	CHECK_FALSE(map.registry.HasComponent<GridMotion>(actor));
	CHECK(MotionOf(map.registry, actor).stepping == Direction::None);
	CHECK(CanStep(map.registry, actor, Direction::Right));

	Request(map.registry, actor, Direction::Right, true);
	REQUIRE(map.registry.HasComponent<GridMotion>(actor));
	CHECK(map.registry.GetComponent<GridMotion>(actor).wanted == Direction::Right);
	CHECK(map.registry.GetComponent<GridMotion>(actor).running);

	const Entity notAnActor = map.registry.Create();
	Request(map.registry, notAnActor, Direction::Right);
	CHECK_FALSE(map.registry.HasComponent<GridMotion>(notAnActor)); // nothing to move
}

TEST_CASE("UpdateGridActors gives every actor a GridMotion", "[grid][actor]")
{
	Map map;
	const Entity actor = map.AddActor(1, 1);
	UpdateGridActors(map.registry, kStep);
	CHECK(map.registry.HasComponent<GridMotion>(actor));
}
