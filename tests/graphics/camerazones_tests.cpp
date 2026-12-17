#include <catch2/catch_test_macros.hpp>
#include <optional>

#include "graphics/camera.hpp"
#include "graphics/camerafollow.hpp"
#include "graphics/camerazones.hpp"

using namespace engine::graphics;

namespace
{
	CameraZones TwoRooms()
	{
		CameraZones z;
		z.Add({{0, 0}, {640, 360}});
		z.Add({{640, 0}, {640, 360}});
		return z;
	}
} // namespace

TEST_CASE("Zones ignore empty rectangles and find the smallest holder", "[graphics][camera][zones]")
{
	CameraZones z;
	CHECK_FALSE(z.Add({{0, 0}, {0, 10}}).has_value());
	CHECK(z.Count() == 0);
	z.Add({{0, 0}, {1000, 1000}});
	z.Add({{100, 100}, {50, 50}});
	CHECK(z.Find({10, 10}) == 0);
	CHECK(z.Find({120, 120}) == 1);
	CHECK_FALSE(z.Find({2000, 0}).has_value());
}

TEST_CASE("No bounds until a zone is found; the first zone starts without a glide", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	CHECK_FALSE(z.Bounds().has_value());
	z.Update({700, 100}, 0.016);
	REQUIRE(z.Current().has_value());
	CHECK(*z.Current() == 1);
	CHECK_FALSE(z.InTransition());
	CHECK(z.Bounds()->topLeft.x == 640.0f);
}

TEST_CASE("Walking into another room glides the limits", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	z.Update({100, 100}, 0.016);
	z.Update({700, 100}, 0.016);
	CHECK(*z.Current() == 1);
	CHECK(z.InTransition());
	CHECK(z.Bounds()->topLeft.x < 640.0f);
	z.Update({700, 100}, 0.25);
	const float mid = z.Bounds()->topLeft.x;
	CHECK(mid > 0.0f);
	CHECK(mid < 640.0f);
	z.Update({700, 100}, 1.0);
	CHECK_FALSE(z.InTransition());
	CHECK(z.Progress() == 1.0f);
	CHECK(z.Bounds()->topLeft.x == 640.0f);
}

TEST_CASE("A zero transition cuts, and leaving every zone keeps the room", "[graphics][camera][zones]")
{
	CameraZones z;
	z.defaultTransition = 0.0f;
	z.Add({{0, 0}, {100, 100}});
	z.Add({{200, 0}, {100, 100}});
	z.Update({10, 10}, 0.016);
	z.Update({210, 10}, 0.016);
	CHECK_FALSE(z.InTransition());
	CHECK(z.Bounds()->topLeft.x == 200.0f);
	z.Update({5000, 5000}, 0.016);
	CHECK(*z.Current() == 1);
}

TEST_CASE("A zone's own transition time overrides the default", "[graphics][camera][zones]")
{
	CameraZones z;
	z.Add({{0, 0}, {100, 100}});
	z.Add({{200, 0}, {100, 100}, 0.0f});
	z.Update({10, 10}, 0.016);
	z.Update({210, 10}, 0.016);
	CHECK_FALSE(z.InTransition());
}

TEST_CASE("Snap jumps without a glide and Clear forgets everything", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	z.Update({100, 100}, 0.016);
	z.Snap({700, 100});
	CHECK(*z.Current() == 1);
	CHECK_FALSE(z.InTransition());
	z.Clear();
	CHECK_FALSE(z.Current().has_value());
	CHECK_FALSE(z.Bounds().has_value());
}

TEST_CASE("The camera follows the target inside the zone's limits", "[graphics][camera][zones]")
{
	Camera camera;
	camera.logicalWidth = 640;
	camera.logicalHeight = 360;
	CameraZones z;
	z.Add({{0, 0}, {1000, 1000}});
	CameraFollowState state;
	z.Update({990, 990}, 0.016);
	FollowCamera(camera, state, {990, 990}, z.Bounds(), {}, 0.016f);
	const Position view = camera.ViewSize();
	CHECK(camera.position.x == 1000.0f - view.x);
	CHECK(camera.position.y == 1000.0f - view.y);
}

TEST_CASE("A target on the shared edge does not flip rooms back and forth", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	z.Update({700, 100}, 0.016); // room 1
	for (int i = 0; i < 5; ++i)
		z.Update({640, 100}, 0.016); // exactly on the edge both rooms share
	CHECK(*z.Current() == 1);
	CHECK_FALSE(z.InTransition());
	z.Update({600, 100}, 0.016); // really back in room 0
	CHECK(*z.Current() == 0);
}

TEST_CASE("Snap outside every zone keeps the current room", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	z.Update({100, 100}, 0.016);
	z.Snap({9000, 9000});
	REQUIRE(z.Current().has_value());
	CHECK(*z.Current() == 0);
	CHECK(z.Bounds().has_value());
}

TEST_CASE("Clear in the middle of a transition stops it", "[graphics][camera][zones]")
{
	CameraZones z = TwoRooms();
	z.Update({100, 100}, 0.016);
	z.Update({700, 100}, 0.1);
	REQUIRE(z.InTransition());
	z.Clear();
	CHECK_FALSE(z.InTransition());
	CHECK_FALSE(z.Bounds().has_value());
	CHECK(z.Progress() == 1.0f);
}

TEST_CASE("Zones work with a dead zone and smoothing", "[graphics][camera][zones]")
{
	Camera camera;
	camera.logicalWidth = 200;
	camera.logicalHeight = 100;
	CameraZones z;
	z.Add({{0, 0}, {1000, 500}});
	CameraFollowOptions options;
	options.deadZone = {40, 20};
	options.smoothing = 0.1f;
	CameraFollowState state;
	Position target{500, 250};
	z.Update(target, 0.016);
	for (int i = 0; i < 300; ++i)
		FollowCamera(camera, state, target, z.Bounds(), options, 0.016f); // settle
	const Position start = camera.position;
	target = {490, 250}; // the view centre is still inside the dead zone box around it: the view stays
	FollowCamera(camera, state, target, z.Bounds(), options, 0.016f);
	CHECK(camera.position.x == start.x);
	target = {900, 250}; // pushes past the edge: the view moves toward it, never past the room
	for (int i = 0; i < 600; ++i)
		FollowCamera(camera, state, target, z.Bounds(), options, 0.016f);
	CHECK(camera.position.x > start.x);
	CHECK(camera.position.x <= 1000.0f - 200.0f);
}

TEST_CASE("A glide interrupted by a third room starts from where the limits are", "[graphics][camera][zones]")
{
	CameraZones z;
	z.Add({{0, 0}, {100, 100}});
	z.Add({{200, 0}, {100, 100}});
	z.Add({{400, 0}, {100, 100}});
	z.Update({10, 10}, 0.016);
	z.Update({210, 10}, 0.25); // halfway into a glide to room 1
	const float mid = z.Bounds()->topLeft.x;
	REQUIRE(mid > 0.0f);
	REQUIRE(mid < 200.0f);
	z.Update({410, 10}, 0.0); // third room: no jump in the limits
	CHECK(*z.Current() == 2);
	CHECK(z.Bounds()->topLeft.x == mid);
	z.Update({410, 10}, 5.0);
	CHECK(z.Bounds()->topLeft.x == 400.0f);
}

TEST_CASE("Update and Snap report a room change once", "[graphics][camera][zones]")
{
	CameraZones z;
	z.Add({{0, 0}, {100, 100}});
	z.Add({{200, 0}, {100, 100}});
	const auto first = z.Update({10, 10}, 0.016); // the first room found
	REQUIRE(first.has_value());
	CHECK_FALSE(first->from.has_value());
	CHECK(first->to == 0);
	CHECK_FALSE(z.Update({20, 10}, 0.016).has_value()); // same room
	const auto moved = z.Update({210, 10}, 0.016);
	REQUIRE(moved.has_value());
	CHECK(moved->from == std::optional<std::size_t>{0});
	CHECK(moved->to == 1);
	CHECK_FALSE(z.Update({210, 10}, 0.1).has_value()); // gliding is not a new change
	CHECK_FALSE(z.Update({150, 10}, 0.1).has_value()); // between rooms keeps the current one
	const auto snapped = z.Snap({10, 10});
	REQUIRE(snapped.has_value());
	CHECK(snapped->to == 0);
	CHECK_FALSE(z.Snap({10, 10}).has_value());
}
