#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "ecs/registry.hpp"
#include "ecs/stableid.hpp"
#include "graphics/roomzone.hpp"

using namespace engine;
using namespace engine::graphics;

namespace
{
	ecs::Entity AddRoom(ecs::Registry& registry, Position at, float w, float h, float transition = -1.0f)
	{
		const ecs::Entity room = registry.Create();
		registry.Add<Transform>(room, Transform{.position = at});
		registry.Add<RoomZone>(room, RoomZone{.width = w, .height = h, .transition = transition});
		return room;
	}
} // namespace

TEST_CASE("BuildCameraZones makes a zone per RoomZone entity", "[graphics][camera][zones]")
{
	ecs::Registry registry;
	const ecs::Entity a = AddRoom(registry, {0, 0}, 640, 360);
	const ecs::Entity b = AddRoom(registry, {640, 0}, 320, 180, 0.0f);
	AddRoom(registry, {0, 400}, 0, 100);        // no area: skipped
	const ecs::Entity bare = registry.Create(); // a RoomZone with no Transform: skipped
	registry.Add<RoomZone>(bare, RoomZone{.width = 10, .height = 10});

	CameraZones zones;
	std::vector<ecs::Entity> rooms;
	CHECK(BuildCameraZones(registry, zones, &rooms) == 2);
	REQUIRE(rooms.size() == 2);
	CHECK(rooms[0] == a);
	CHECK(rooms[1] == b);
	CHECK(zones.At(1).topLeft.x == 640.0f);
	CHECK(zones.At(1).transition == 0.0f);
	const auto change = zones.Snap({700, 10});
	REQUIRE(change.has_value());
	CHECK(rooms[change->to] == b);
}

TEST_CASE("BuildCameraZones replaces the earlier zones after a room goes", "[graphics][camera][zones]")
{
	ecs::Registry registry;
	const ecs::Entity a = AddRoom(registry, {0, 0}, 100, 100);
	AddRoom(registry, {200, 0}, 100, 100);
	CameraZones zones;
	CHECK(BuildCameraZones(registry, zones) == 2);
	registry.Destroy(a);
	CHECK(BuildCameraZones(registry, zones) == 1);
	CHECK(zones.Count() == 1);
	CHECK_FALSE(zones.Current().has_value());
}

TEST_CASE("BuildCameraZones order does not depend on entity numbers", "[graphics][camera][zones][determinism]")
{
	ecs::Registry registry;
	const ecs::Entity filler = registry.Create();
	const ecs::Entity right = AddRoom(registry, {640, 0}, 320, 180); // number 1
	registry.Destroy(filler);
	const ecs::Entity left = AddRoom(registry, {0, 0}, 640, 360); // reuses number 0
	REQUIRE(left.id < right.id);
	registry.Add<ecs::StableId>(right, ecs::StableId{1});
	registry.Add<ecs::StableId>(left, ecs::StableId{2});

	CameraZones zones;
	std::vector<ecs::Entity> rooms;
	REQUIRE(BuildCameraZones(registry, zones, &rooms) == 2);
	CHECK(rooms[0] == right); // lowest StableId first, though it has the higher entity number
	CHECK(rooms[1] == left);
}
