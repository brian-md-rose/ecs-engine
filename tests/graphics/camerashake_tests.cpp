#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <optional>

#include "graphics/camera.hpp"
#include "graphics/camerafollow.hpp"
#include "graphics/camerashake.hpp"
#include "graphics/screenfade.hpp"

using namespace engine::graphics;

TEST_CASE("A shake adds trauma up to 1 and dies away", "[graphics][camera][shake]")
{
	CameraShake shake;
	CHECK_FALSE(shake.IsShaking());
	shake.Add(0.7f);
	shake.Add(0.7f);
	CHECK(shake.Trauma() == 1.0f);
	shake.Add(-5.0f);
	CHECK(shake.Trauma() == 1.0f);
	shake.options.decayPerSecond = 2.0f;
	shake.Update(0.25);
	CHECK(shake.Trauma() == 0.5f);
	shake.Update(10.0);
	CHECK(shake.Trauma() == 0.0f);
	CHECK_FALSE(shake.IsShaking());
}

TEST_CASE("Apply jolts the offset within reach and settles to zero", "[graphics][camera][shake]")
{
	Camera camera{.logicalWidth = 640, .logicalHeight = 360};
	camera.position = {50.0f, 60.0f};
	CameraShake shake;
	shake.options.maxOffset = 10.0f;
	shake.Add(0.5f); // reach 10 * 0.25 = 2.5
	bool moved = false;
	for (int i = 0; i < 50; ++i)
	{
		shake.Apply(camera);
		CHECK(std::abs(camera.offset.x) <= 3.0f);
		CHECK(std::abs(camera.offset.y) <= 3.0f);
		CHECK(camera.offset.x == std::round(camera.offset.x));
		if (camera.offset.x != 0.0f || camera.offset.y != 0.0f) moved = true;
	}
	CHECK(moved);
	CHECK(camera.position.x == 50.0f);
	CHECK(camera.position.y == 60.0f);
	shake.Stop();
	shake.Apply(camera);
	CHECK(camera.offset.x == 0.0f);
	CHECK(camera.offset.y == 0.0f);
}

TEST_CASE("The same seed shakes the same way", "[graphics][camera][shake]")
{
	auto run = [](std::uint64_t seed)
	{
		CameraShake shake(seed);
		shake.Add(1.0f);
		Camera camera{.logicalWidth = 640, .logicalHeight = 360};
		float sum = 0.0f;
		for (int i = 0; i < 10; ++i)
		{
			shake.Apply(camera);
			sum = sum * 3.0f + camera.offset.x + camera.offset.y * 7.0f;
		}
		return sum;
	};
	CHECK(run(1) == run(1));
	CHECK(run(1) != run(2)); // the seed is used
}

TEST_CASE("A dead zone lets the target roam and then pushes the view", "[graphics][camera][follow]")
{
	Camera camera{.logicalWidth = 640, .logicalHeight = 360};
	CameraFollowState state;
	const CameraFollowOptions options{.deadZone = {100.0f, 40.0f}};
	// Start centred on (1000, 500): the view's top-left is (680, 320).
	FollowCamera(camera, state, {1000.0f, 500.0f}, std::nullopt, options, 0.016f);
	CHECK(camera.position.x == 680.0f);
	// Inside the box (50 either side horizontally, 20 vertically): the view stays.
	FollowCamera(camera, state, {1040.0f, 515.0f}, std::nullopt, options, 0.016f);
	CHECK(camera.position.x == 680.0f);
	CHECK(camera.position.y == 320.0f);
	// Pushing past the right edge drags the view just far enough to keep the target on the box edge.
	FollowCamera(camera, state, {1100.0f, 500.0f}, std::nullopt, options, 0.016f);
	CHECK(camera.position.x == 730.0f);
	// And past the bottom edge.
	FollowCamera(camera, state, {1100.0f, 560.0f}, std::nullopt, options, 0.016f);
	CHECK(camera.position.y == 360.0f);
}

TEST_CASE("A zero dead zone follows exactly, as before", "[graphics][camera][follow]")
{
	Camera camera{.logicalWidth = 640, .logicalHeight = 360};
	CameraFollowState state;
	FollowCamera(camera, state, {1234.0f, 777.0f}, std::nullopt, {}, 0.016f);
	CHECK(camera.position.x == 914.0f);
	CHECK(camera.position.y == 597.0f);
}

TEST_CASE("A flash covers the screen at once and fades away", "[graphics][fade][flash]")
{
	ScreenFade fade;
	fade.Flash({255, 255, 255}, 0.5f);
	CHECK(fade.Opacity() == 1.0f);
	CHECK(fade.color.r == 255);
	fade.Update(0.25);
	CHECK(fade.Opacity() == 0.5f);
	fade.Update(0.5);
	CHECK(fade.IsClear());
}
