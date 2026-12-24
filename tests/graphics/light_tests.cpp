#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "ecs/lightingsystem.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/camera.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/hidden.hpp"
#include "graphics/light.hpp"
#include "graphics/shape.hpp"
#include "graphics/transform.hpp"

using namespace engine::graphics;
using engine::ecs::Entity;
using engine::ecs::Registry;

namespace
{
	constexpr Camera kCamera{.logicalWidth = 200, .logicalHeight = 100};

	Entity AddLight(Registry& registry, Position at, Light light = {})
	{
		const Entity entity = registry.Create();
		registry.Add<Transform>(entity, Transform{.position = at});
		registry.Add<Light>(entity, light);
		return entity;
	}
} // namespace

TEST_CASE("Flicker stays between 1 - flicker and 1, and is off at 0", "[graphics][light]")
{
	Light steady;
	CHECK(FlickerFactor(steady, 1.23f) == 1.0f);
	Light wavering{.flicker = 0.4f};
	for (int i = 0; i < 200; ++i)
	{
		const float factor = FlickerFactor(wavering, static_cast<float>(i) * 0.037f);
		CHECK(factor >= 0.6f - 0.0001f);
		CHECK(factor <= 1.0f);
	}
	// The same time and settings always give the same brightness; the phase moves it.
	CHECK(FlickerFactor(wavering, 0.5f) == FlickerFactor(wavering, 0.5f));
	Light shifted = wavering;
	shifted.flickerPhase = 2.0f;
	CHECK(FlickerFactor(wavering, 0.5f) != FlickerFactor(shifted, 0.5f));
}

TEST_CASE("A light gradient is brightest in the middle and black at the edge", "[graphics][light]")
{
	for (const LightFalloff falloff : {LightFalloff::Smooth, LightFalloff::Linear, LightFalloff::Hard})
	{
		const Image image = MakeLightGradient(falloff, 32);
		REQUIRE(image.Width() == 32);
		CHECK(image.At(16, 16).r >= 235);
		CHECK(image.At(0, 0).r == 0);
		CHECK(image.At(31, 16).r < 40);
		CHECK(image.At(16, 16).a == 255);
		CHECK(image.At(16, 16).r >= image.At(16, 24).r);
		CHECK(image.At(16, 24).r >= image.At(16, 30).r);
	}
}

TEST_CASE("Lights are only gathered when asked for, and only the visible ones", "[graphics][light][batch]")
{
	Registry registry;
	AddLight(registry, {100.0f, 50.0f}, {.radius = 20.0f, .color = {200, 100, 50}, .intensity = 0.5f});
	AddLight(registry, {1000.0f, 50.0f}); // far off to the side
	DrawBatch batch;
	batch.Build(registry, BatchSettings{.camera = kCamera});
	CHECK(batch.Lights().empty());

	batch.Build(registry, BatchSettings{.camera = kCamera, .collectLights = true});
	REQUIRE(batch.Lights().size() == 1);
	CHECK(batch.Lights()[0].center.x == 100.0f);
	CHECK(batch.Lights()[0].radius == 20.0f);
	const Color color = batch.Lights()[0].color;
	CHECK(color.r == 100);
	CHECK(color.g == 50);
	CHECK(color.b == 25);
	CHECK(color.a == 255);
}

TEST_CASE("The lights nearest the middle win when there are too many", "[graphics][light][batch]")
{
	Registry registry;
	AddLight(registry, {10.0f, 10.0f}, {.radius = 5.0f});
	AddLight(registry, {100.0f, 50.0f}, {.radius = 6.0f});
	AddLight(registry, {150.0f, 50.0f}, {.radius = 7.0f});
	DrawBatch batch;
	batch.Build(registry, BatchSettings{.camera = kCamera, .collectLights = true, .maxLights = 2});
	REQUIRE(batch.Lights().size() == 2);
	CHECK(batch.Lights()[0].radius == 6.0f);
	CHECK(batch.Lights()[1].radius == 7.0f);
}

TEST_CASE("Hidden lights are skipped, and a camera zoom scales the radius", "[graphics][light][batch]")
{
	Registry registry;
	const Entity hidden = AddLight(registry, {100.0f, 50.0f}, {.radius = 10.0f});
	registry.Add<Hidden>(hidden);
	AddLight(registry, {100.0f, 50.0f}, {.radius = 10.0f});
	Camera zoomed = kCamera;
	zoomed.zoom = 2;
	DrawBatch batch;
	batch.Build(registry, BatchSettings{.camera = zoomed, .collectLights = true});
	REQUIRE(batch.Lights().size() == 1);
	CHECK(batch.Lights()[0].radius == 20.0f);
}

TEST_CASE("Runs from the overlay layer up are marked, so they draw after the light", "[graphics][light][batch]")
{
	Registry registry;
	for (const std::uint8_t layer : {std::uint8_t{0}, std::uint8_t{3}, std::uint8_t{5}})
	{
		const Entity entity = registry.Create();
		registry.Add<Transform>(entity, Transform{.position = {10.0f * layer, 0.0f}});
		registry.Add<Shape>(entity, Shape{.width = 4.0f, .height = 4.0f, .layer = layer});
	}
	DrawBatch batch;
	batch.Build(registry, BatchSettings{.camera = kCamera, .collectLights = true, .overlayFromLayer = 4});
	// Layers 0 and 3 share a run (same clip, look and blend); layer 5 is the overlay.
	REQUIRE(batch.Runs().size() == 2);
	CHECK_FALSE(batch.Runs()[0].overlay);
	CHECK(batch.Runs()[1].overlay);

	batch.Build(registry, BatchSettings{.camera = kCamera, .overlayFromLayer = 4});
	REQUIRE(batch.Runs().size() == 1);
	CHECK_FALSE(batch.Runs()[0].overlay);
}

TEST_CASE("Equally near lights are kept by position, not by registry order", "[graphics][light][batch]")
{
	// (60, 50) and (140, 50) are both 40 from the middle of the view.
	for (const bool leftFirst : {true, false})
	{
		Registry registry;
		if (leftFirst)
		{
			AddLight(registry, {60.0f, 50.0f}, {.radius = 5.0f});
			AddLight(registry, {140.0f, 50.0f}, {.radius = 6.0f});
		}
		else
		{
			AddLight(registry, {140.0f, 50.0f}, {.radius = 6.0f});
			AddLight(registry, {60.0f, 50.0f}, {.radius = 5.0f});
		}
		DrawBatch batch;
		batch.Build(registry, BatchSettings{.camera = kCamera, .collectLights = true, .maxLights = 1});
		REQUIRE(batch.Lights().size() == 1);
		CHECK(batch.Lights()[0].radius == 5.0f);
	}
}

TEST_CASE("LightingSystem advances the lighting resource's time, and does nothing without one", "[graphics][light]")
{
	engine::ecs::World world;
	engine::ecs::FrameContext context;
	context.dt = 0.25;
	engine::ecs::LightingSystem(world, context); // no resource: fine
	auto& lighting = world.resources.Emplace<Lighting>();
	engine::ecs::LightingSystem(world, context);
	engine::ecs::LightingSystem(world, context);
	CHECK(lighting.time == 0.5f);
}
