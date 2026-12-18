#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/stableid.hpp"
#include "ecs/world.hpp"
#include "graphics/interpolation.hpp"
#include "maps/portals.hpp"

using namespace engine;
using namespace engine::maps;

namespace
{
	ecs::Entity AddPortal(ecs::Registry& r, graphics::Position at, float w, float h, const char* map, const char* spawn)
	{
		const ecs::Entity e = r.Create();
		r.Add<graphics::Transform>(e, graphics::Transform{.position = at});
		r.Add<Portal>(e, Portal{.width = w, .height = h, .toMap = map, .toSpawn = spawn});
		return e;
	}

	ecs::Entity AddPlayer(ecs::Registry& r, graphics::Position at)
	{
		const ecs::Entity e = r.Create();
		r.Add<graphics::Transform>(e, graphics::Transform{.position = at});
		r.Add<collision::Collider>(e, collision::Collider{.width = 10, .height = 20});
		r.Add<PortalTrigger>(e, PortalTrigger{});
		return e;
	}
} // namespace

TEST_CASE("A body touching a portal gets its target", "[maps][portals]")
{
	ecs::Registry r;
	AddPortal(r, {100, 0}, 32, 64, "forest", "cave door");
	const ecs::Entity player = AddPlayer(r, {0, 0});
	CHECK_FALSE(TouchedPortal(r).has_value());
	r.GetComponent<graphics::Transform>(player).position = {95, 10}; // 95..105 overlaps 100..132
	const auto target = TouchedPortal(r);
	REQUIRE(target.has_value());
	CHECK(target->map == "forest");
	CHECK(target->spawn == "cave door");
}

TEST_CASE("Only PortalTrigger bodies take portals, and a bare point must be inside", "[maps][portals]")
{
	ecs::Registry r;
	AddPortal(r, {0, 0}, 10, 10, "a", "s");
	const ecs::Entity npc = r.Create();
	r.Add<graphics::Transform>(npc, graphics::Transform{.position = {5, 5}});
	CHECK_FALSE(TouchedPortal(r).has_value());
	const ecs::Entity point = r.Create();
	r.Add<graphics::Transform>(point, graphics::Transform{.position = {50, 5}});
	r.Add<PortalTrigger>(point, PortalTrigger{});
	CHECK_FALSE(TouchedPortal(r).has_value());
	r.GetComponent<graphics::Transform>(point).position = {5, 5};
	CHECK(TouchedPortal(r).has_value());
}

TEST_CASE("PlaceAtFreeSpawn moves the body, stops it and drops the slide", "[maps][portals]")
{
	ecs::Registry r;
	const ecs::Entity spawn = r.Create();
	r.Add<graphics::Transform>(spawn, graphics::Transform{.position = {300, 40}});
	r.Add<FreeSpawn>(spawn, FreeSpawn{.name = "cave door", .facing = -1});
	const ecs::Entity player = AddPlayer(r, {0, 0});
	r.Add<collision::Velocity>(player, collision::Velocity{50, 80});
	r.Add<graphics::Interpolation>(player, graphics::Interpolation{.hasPrevious = true});

	CHECK_FALSE(PlaceAtFreeSpawn(r, player, "missing").has_value());
	CHECK(r.GetComponent<graphics::Transform>(player).position.x == 0.0f);
	const auto used = PlaceAtFreeSpawn(r, player, "cave door");
	REQUIRE(used.has_value());
	CHECK(used->facing == -1);
	CHECK(r.GetComponent<graphics::Transform>(player).position.x == 300.0f);
	CHECK(r.GetComponent<collision::Velocity>(player).y == 0.0f);
	CHECK_FALSE(r.GetComponent<graphics::Interpolation>(player).hasPrevious);
	CHECK(FirstFreeSpawn(r)->position.y == 40.0f);
}

TEST_CASE("PortalSystem asks MapTransition to go, once, while idle", "[maps][portals]")
{
	ecs::World world;
	engine::ecs::FrameContext context;
	context.dt = 0.1;
	AddPortal(world.registry, {100, 0}, 32, 64, "forest", "cave door");
	const ecs::Entity player = AddPlayer(world.registry, {0, 0});

	PortalSystem(world, context); // no MapTransition resource: nothing happens, nothing crashes
	auto& transition = world.resources.Emplace<MapTransition>();
	int loads = 0;
	WarpTarget loaded;
	transition.load = [&](ecs::World&, const WarpTarget& target)
	{
		++loads;
		loaded = target;
	};

	PortalSystem(world, context); // the player is away from the door
	CHECK_FALSE(transition.Busy());

	world.registry.GetComponent<graphics::Transform>(player).position = {98, 10};
	PortalSystem(world, context);
	CHECK(transition.Busy());
	PortalSystem(world, context); // busy: no second request
	transition.UpdateWithoutFade(world);
	CHECK(loads == 1);
	CHECK(loaded.map == "forest");
	CHECK(loaded.spawn == "cave door");
	CHECK_FALSE(transition.Busy());
}

TEST_CASE("FirstFreeSpawn, a missing spawn name and a body on the portal's edge", "[maps][portals]")
{
	ecs::Registry r;
	CHECK_FALSE(FirstFreeSpawn(r).has_value());
	const ecs::Entity spawn = r.Create();
	r.Add<graphics::Transform>(spawn, graphics::Transform{.position = {7, 9}});
	r.Add<FreeSpawn>(spawn, FreeSpawn{.name = "a"});
	CHECK(FirstFreeSpawn(r)->position.x == 7.0f);
	CHECK_FALSE(FindFreeSpawn(r, "b").has_value());

	AddPortal(r, {100, 0}, 10, 10, "m", "s");
	const ecs::Entity point = r.Create();
	r.Add<graphics::Transform>(point, graphics::Transform{.position = {100, 0}});
	r.Add<PortalTrigger>(point);
	CHECK(TouchedPortal(r).has_value()); // the top-left edge is inside
	r.GetComponent<graphics::Transform>(point).position = {110, 5};
	CHECK_FALSE(TouchedPortal(r).has_value()); // the right edge is outside
}

namespace
{
	// Entities made after a destroy reuse its number, so the same room built a second time lists its entities in a
	// different order. Builds two spawns so the one meant to be first has the HIGHER entity number.
	void AddSpawnsAfterIdReuse(ecs::Registry& r, std::int64_t firstId, std::int64_t secondId)
	{
		const ecs::Entity filler = r.Create();
		const ecs::Entity later = r.Create(); // number 1
		r.Destroy(filler);
		const ecs::Entity earlier = r.Create(); // reuses number 0
		REQUIRE(earlier.id < later.id);
		// `later` is meant to come first; it has the higher number.
		r.Add<graphics::Transform>(later, graphics::Transform{.position = {10, 10}});
		r.Add<FreeSpawn>(later, FreeSpawn{.name = "door", .facing = 1});
		r.Add<graphics::Transform>(earlier, graphics::Transform{.position = {200, 50}});
		r.Add<FreeSpawn>(earlier, FreeSpawn{.name = "door", .facing = -1});
		if (firstId > 0)
		{
			r.Add<ecs::StableId>(later, ecs::StableId{firstId});
			r.Add<ecs::StableId>(earlier, ecs::StableId{secondId});
		}
	}
} // namespace

TEST_CASE("Spawn lookups do not depend on entity numbers after ids are reused", "[maps][portals][determinism]")
{
	SECTION("by StableId")
	{
		ecs::Registry r;
		AddSpawnsAfterIdReuse(r, 1, 2);
		CHECK(FirstFreeSpawn(r)->position.x == 10.0f);
		CHECK(FindFreeSpawn(r, "door")->position.x == 10.0f);
	}
	SECTION("without ids, by position (top, then left)")
	{
		ecs::Registry r;
		AddSpawnsAfterIdReuse(r, 0, 0);
		CHECK(FirstFreeSpawn(r)->position.x == 10.0f);
		CHECK(FindFreeSpawn(r, "door")->facing == 1);
	}
	SECTION("a StableId beats position")
	{
		ecs::Registry r;
		AddSpawnsAfterIdReuse(r, 9, 3); // the spawn at (200, 50) now has the lower id
		CHECK(FirstFreeSpawn(r)->position.x == 200.0f);
	}
}

TEST_CASE("TouchedPortal picks the same portal whatever the entity numbers", "[maps][portals][determinism]")
{
	ecs::Registry r;
	const ecs::Entity filler = r.Create();
	const ecs::Entity high = AddPortal(r, {0, 0}, 20, 20, "north", "s"); // number 1
	r.Destroy(filler);
	const ecs::Entity low = AddPortal(r, {0, 5}, 20, 20, "south", "s"); // reuses number 0
	REQUIRE(low.id < high.id);
	AddPlayer(r, {5, 6}); // touches both
	CHECK(TouchedPortal(r)->map == "north");
	r.Add<ecs::StableId>(low, ecs::StableId{1});
	r.Add<ecs::StableId>(high, ecs::StableId{2});
	CHECK(TouchedPortal(r)->map == "south");
}
