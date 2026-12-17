#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <optional>

#include "ecs/registry.hpp"
#include "graphics/camera.hpp"
#include "graphics/camerafollow.hpp"
#include "grid/gridactor.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using Catch::Approx;
	using namespace engine::graphics;

	constexpr Camera kView{.logicalWidth = 640, .logicalHeight = 360};
	const std::optional<CameraBounds> kMap = CameraBounds{.topLeft = {0.0f, 0.0f}, .size = {2000.0f, 1000.0f}};
} // namespace

TEST_CASE("Without bounds the view centres on the point", "[graphics][camera]")
{
	const Position p = CameraPositionFor(kView, {1000.0f, 500.0f}, std::nullopt);
	CHECK(p.x == 680.0f);
	CHECK(p.y == 320.0f);
}

TEST_CASE("Zoom shrinks the view the point is centred in", "[graphics][camera]")
{
	Camera zoomed = kView;
	zoomed.zoom = 2; // sees 320 x 180
	const Position p = CameraPositionFor(zoomed, {1000.0f, 500.0f}, std::nullopt);
	CHECK(p.x == 840.0f);
	CHECK(p.y == 410.0f);
}

TEST_CASE("The view stops at the map's edges", "[graphics][camera]")
{
	CHECK(CameraPositionFor(kView, {10.0f, 10.0f}, kMap).x == 0.0f);
	CHECK(CameraPositionFor(kView, {10.0f, 10.0f}, kMap).y == 0.0f);
	CHECK(CameraPositionFor(kView, {1990.0f, 990.0f}, kMap).x == 2000.0f - 640.0f);
	CHECK(CameraPositionFor(kView, {1990.0f, 990.0f}, kMap).y == 1000.0f - 360.0f);
	CHECK(CameraPositionFor(kView, {1000.0f, 500.0f}, kMap).x == 680.0f);
}

TEST_CASE("Bounds offset from the origin are respected", "[graphics][camera]")
{
	const std::optional<CameraBounds> shifted = CameraBounds{.topLeft = {100.0f, 50.0f}, .size = {2000.0f, 1000.0f}};
	CHECK(CameraPositionFor(kView, {0.0f, 0.0f}, shifted).x == 100.0f);
	CHECK(CameraPositionFor(kView, {0.0f, 0.0f}, shifted).y == 50.0f);
}

TEST_CASE("A map smaller than the view is centred on that axis", "[graphics][camera]")
{
	const std::optional<CameraBounds> room = CameraBounds{.topLeft = {0.0f, 0.0f}, .size = {400.0f, 1000.0f}};
	const Position p = CameraPositionFor(kView, {50.0f, 50.0f}, room);
	CHECK(p.x == -120.0f); // (400 - 640) / 2: the room sits in the middle
	CHECK(p.y == 0.0f);    // the other axis still follows and clamps
}

TEST_CASE("Following without smoothing puts the view on the target at once", "[graphics][camera]")
{
	Camera camera = kView;
	CameraFollowState state;
	camera.position = {5000.0f, 5000.0f};
	FollowCamera(camera, state, {1000.0f, 500.0f}, kMap, {}, 0.016f);
	CHECK(camera.position.x == 680.0f);
	CHECK(camera.position.y == 320.0f);
}

TEST_CASE("The offset moves the target, and the view still stays in bounds", "[graphics][camera]")
{
	Camera camera = kView;
	CameraFollowState state;
	FollowCamera(camera, state, {1000.0f, 500.0f}, kMap, {.offset = {100.0f, 0.0f}}, 0.016f);
	CHECK(camera.position.x == 780.0f);
	FollowCamera(camera, state, {1900.0f, 500.0f}, kMap, {.offset = {100.0f, 0.0f}}, 0.016f);
	CHECK(camera.position.x == 1360.0f);
}

TEST_CASE("Smoothing closes the gap the same way at any frame rate", "[graphics][camera]")
{
	Camera one = kView;
	Camera many = kView;
	CameraFollowState stateOne;
	CameraFollowState stateMany;
	const CameraFollowOptions options{.smoothing = 0.2f, .roundToPixels = false};
	FollowCamera(one, stateOne, {1000.0f, 500.0f}, kMap, options, 0.2f);
	for (int i = 0; i < 20; ++i)
		FollowCamera(many, stateMany, {1000.0f, 500.0f}, kMap, options, 0.01f);
	CHECK(one.position.x == Approx(680.0f * (1.0f - 0.36787944f)).margin(0.01));
	CHECK(many.position.x == Approx(one.position.x).margin(0.01));
}

TEST_CASE("Rounding keeps the view on whole pixels", "[graphics][camera]")
{
	Camera camera = kView;
	CameraFollowState state;
	FollowCamera(camera, state, {1000.4f, 500.6f}, kMap, {}, 0.016f);
	CHECK(camera.position.x == 680.0f);
	CHECK(camera.position.y == 321.0f);
	camera = kView;
	state = {};
	FollowCamera(camera, state, {1000.4f, 500.6f}, kMap, {.roundToPixels = false}, 0.016f);
	CHECK(camera.position.x == Approx(680.4f));
}

TEST_CASE("A map's bounds and an actor's centre feed the camera", "[graphics][camera][tilemap]")
{
	using namespace engine::tilemap;
	engine::ecs::Registry registry;
	CHECK_FALSE(MapBounds(registry).has_value());
	const auto tileset = registry.Create();
	registry.Add<Tileset>(tileset, Tileset{.source = {0, 0, 40, 20}, .tileWidth = 20, .tileHeight = 20, .flags = {}});
	const auto layer = registry.Create();
	registry.Add<Transform>(layer, Position{10.0f, 20.0f});
	TileLayer tiles{.tileset = tileset, .tiles = {}};
	ResizeLayer(tiles, 100, 50);
	registry.Add<TileLayer>(layer, std::move(tiles));

	const auto bounds = MapBounds(registry);
	REQUIRE(bounds.has_value());
	CHECK(bounds->topLeft.x == 10.0f);
	CHECK(bounds->topLeft.y == 20.0f);
	CHECK(bounds->size.x == 2000.0f);
	CHECK(bounds->size.y == 1000.0f);

	const auto grid = FindMapGrid(registry);
	REQUIRE(grid.has_value());
	engine::grid::GridActor actor{.column = 2, .row = 1};
	const Position centre = engine::grid::ActorCentre(*grid, actor, engine::grid::GridMotion{});
	CHECK(centre.x == 60.0f); // 10 + 2 * 20 + 10
	CHECK(centre.y == 50.0f); // 20 + 1 * 20 + 10
}

TEST_CASE("Smoothing with pixel rounding still reaches the goal instead of stalling short", "[graphics][camera]")
{
	Camera camera = kView;
	CameraFollowState state;
	const CameraFollowOptions options{.smoothing = 0.2f}; // rounds by default
	for (int i = 0; i < 600; ++i)
		FollowCamera(camera, state, {1000.0f, 500.0f}, kMap, options, 1.0f / 60.0f);
	CHECK(camera.position.x == 680.0f);
	CHECK(camera.position.y == 320.0f);
	// Part-way through, the view moves every few frames, not in one jump at the end.
	Camera early = kView;
	CameraFollowState earlyState;
	float last = early.position.x;
	int moves = 0;
	for (int i = 0; i < 60; ++i)
	{
		FollowCamera(early, earlyState, {1000.0f, 500.0f}, kMap, options, 1.0f / 60.0f);
		if (early.position.x != last) ++moves;
		last = early.position.x;
	}
	CHECK(moves > 20);
}
