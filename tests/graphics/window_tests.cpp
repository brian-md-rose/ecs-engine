#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdlib>
#include <string>

#include "ecs/registry.hpp"
#include "graphics/atlas.hpp"
#include "graphics/display.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "graphics/renderer2d.hpp"
#include "graphics/light.hpp"
#include "graphics/shape.hpp"
#include "graphics/transform.hpp"
#include "graphics/window.hpp"

// Live tests of the window and renderer settings, on SDL's offscreen video driver so they need no
// display. If a machine can't make even that window, they skip rather than fail.
namespace
{
	using engine::graphics::Renderer;
	using engine::graphics::Scaling;
	using engine::graphics::Window;
	using engine::graphics::WindowMode;

	// Chosen before main, so SDL has not looked for a video driver yet whatever test runs first. A driver the
	// user picked in the environment wins.
	[[maybe_unused]] const bool kOffscreenChosen = []
	{
#ifdef _WIN32
		char* chosen = nullptr;
		std::size_t length = 0;
		if (_dupenv_s(&chosen, &length, "SDL_VIDEO_DRIVER") != 0 || chosen == nullptr)
		{
			_putenv_s("SDL_VIDEO_DRIVER", "offscreen");
		}
		std::free(chosen);
#else
		setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
#endif
		return true;
	}();
} // namespace

TEST_CASE("The renderer changes its scaling and VSync after it is made", "[window][display]")
{
	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 160, 90, Scaling::Integer);
	if (!renderer.IsValid()) SKIP("no renderer");

	CHECK(renderer.GetScaling() == Scaling::Integer);
	CHECK(renderer.SetScaling(Scaling::Fit));
	CHECK(renderer.GetScaling() == Scaling::Fit);
	CHECK(renderer.SetScaling(Scaling::Integer));
	CHECK(renderer.GetScaling() == Scaling::Integer);
	renderer.SetVSync(false); // a driver may refuse; it must not crash
	renderer.SetVSync(true);
}

TEST_CASE("A window can switch between its modes without failing", "[window][display]")
{
	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");

	// The offscreen driver may not support every mode, so only check that nothing throws or crashes and
	// that the window is still usable afterwards.
	window.SetMode(WindowMode::Borderless, 0, 0);
	window.SetMode(WindowMode::Fullscreen, 640, 360);
	window.SetMode(WindowMode::Windowed, 400, 300);
	CHECK(window.IsValid());

	for (const engine::graphics::Resolution& size : window.Resolutions())
	{
		CHECK(size.width > 0);
		CHECK(size.height > 0);
	}
}

TEST_CASE("The renderer reads back the window and the logical picture", "[window][screenshot]")
{
	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 80, 45, Scaling::Integer); // 4x in a 320x180 window
	if (!renderer.IsValid()) SKIP("no renderer");

	renderer.Clear(200, 100, 50);
	const engine::graphics::Image whole = renderer.ReadWindowPixels();
	REQUIRE_FALSE(whole.IsEmpty());
	CHECK(whole.At(0, 0) == engine::graphics::Rgba{200, 100, 50, 255});

	const engine::graphics::Image logical = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(logical.IsEmpty());
	CHECK(logical.Width() == 80);
	CHECK(logical.Height() == 45);
	CHECK(logical.At(79, 44) == engine::graphics::Rgba{200, 100, 50, 255});
}

TEST_CASE("Reading the logical picture leaves out the letterbox bars", "[window][screenshot]")
{
	Window window("test", 320, 200);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 80, 45, Scaling::Integer); // 4x is 320x180: 10 pixel bars above and below
	if (!renderer.IsValid()) SKIP("no renderer");

	renderer.Clear(200, 100, 50);
	const engine::graphics::Image whole = renderer.ReadWindowPixels();
	if (whole.Width() != 320 || whole.Height() != 200) SKIP("the driver's window is not the size asked for");

	const engine::graphics::Image logical = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(logical.IsEmpty());
	CHECK(logical.Width() == 80);
	CHECK(logical.Height() == 45);
	// What is in the picture is what is under the 320x180 area, so it matches the window's pixel inside it.
	CHECK(logical.At(0, 0) == whole.At(0, 10));
	CHECK(logical.At(79, 44) == whole.At(319, 189));
}

TEST_CASE("Flat and outline sprites draw from their own copies of the atlas", "[window][drawlist]")
{
	using engine::graphics::Image;
	using engine::graphics::Rgba;

	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 80, 45, Scaling::Integer);
	if (!renderer.IsValid()) SKIP("no renderer");

	Image red(4, 4);
	for (int y = 0; y < 4; ++y)
		for (int x = 0; x < 4; ++x) red.Set(x, y, Rgba{200, 0, 0, 255});
	const std::array<const Image*, 1> images{&red};
	const engine::graphics::Atlas atlas = engine::graphics::PackAtlas(images);
	const engine::graphics::PixelRect part = atlas.regions[0];

	engine::graphics::Renderer2D renderer2d(engine::graphics::Camera{.logicalWidth = 80, .logicalHeight = 45});
	renderer2d.SetAtlas(atlas);
	engine::ecs::Registry registry;
	renderer.Clear(0, 0, 0);
	using engine::graphics::SpriteLook;
	renderer2d.Screen().AddSprite(part, {10.0f, 10.0f});
	renderer2d.Screen().AddSprite(part, {30.0f, 10.0f}, {0, 0, 255}, 0, 0, 0, false, engine::graphics::kNoDepth,
	                              SpriteLook::Flat);
	renderer2d.Screen().AddSprite(part, {50.0f, 10.0f}, {0, 255, 0}, 0, 0, 0, false, engine::graphics::kNoDepth,
	                              SpriteLook::Outline);
	renderer2d.Draw(renderer, registry, 1.0f);

	const Image picture = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(picture.IsEmpty());
	CHECK(picture.At(11, 11) == Rgba{200, 0, 0, 255}); // as drawn
	CHECK(picture.At(31, 11) == Rgba{0, 0, 255, 255}); // one flat colour
	CHECK(picture.At(51, 11) == Rgba{0, 0, 0, 255});   // the outline leaves the middle empty...
	CHECK(picture.At(49, 11) == Rgba{0, 255, 0, 255}); // ...and lies just outside the shape
	CHECK(picture.At(54, 11) == Rgba{0, 255, 0, 255});
}

TEST_CASE("Additive sprites add to the picture; lights brighten the dark and the HUD stays unlit", "[window][light]")
{
	using engine::graphics::BlendMode;
	using engine::graphics::Image;
	using engine::graphics::Rgba;

	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 80, 45, Scaling::Integer);
	if (!renderer.IsValid()) SKIP("no renderer");

	engine::graphics::Renderer2D renderer2d(engine::graphics::Camera{.logicalWidth = 80, .logicalHeight = 45});
	const Image dot(2, 2);
	const std::array<const Image*, 1> images{&dot};
	renderer2d.SetAtlas(engine::graphics::PackAtlas(images)); // shapes sample the atlas's white pixel
	engine::ecs::Registry registry;
	const auto addBox = [&registry](float x, float y, float size, engine::graphics::Color color, std::uint8_t layer,
	                                BlendMode blend = BlendMode::Alpha)
	{
		const auto entity = registry.Create();
		registry.Add<engine::graphics::Transform>(entity, engine::graphics::Transform{.position = {x, y}});
		registry.Add<engine::graphics::Shape>(entity, engine::graphics::Shape{.width = size,
		                                                                     .height = size,
		                                                                     .color = color,
		                                                                     .layer = layer,
		                                                                     .blend = blend});
	};
	addBox(0.0f, 0.0f, 80.0f, {100, 100, 100}, 0); // the floor
	addBox(10.0f, 10.0f, 6.0f, {50, 60, 70}, 1, BlendMode::Additive);
	addBox(60.0f, 30.0f, 8.0f, {255, 0, 0}, 9); // HUD, above the lit layers

	renderer.Clear(0, 0, 0);
	renderer2d.Draw(renderer, registry, 1.0f);
	Image picture = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(picture.IsEmpty());
	CHECK(picture.At(5, 5) == Rgba{100, 100, 100, 255});
	// SDL's software renderer (the fallback with no GPU, as on a test machine) draws additive triangles as plain
	// copies, so the sum is only checked on a real backend.
	if (renderer.BackendName() != "software") CHECK(picture.At(12, 12) == Rgba{150, 160, 170, 255}); // added to the floor

	// Dark everywhere except round a white light; layers 9 and up are not darkened.
	renderer2d.Lighting().enabled = true;
	renderer2d.Lighting().ambient = {0, 0, 0};
	renderer2d.Lighting().litBelowLayer = 9;
	renderer2d.Lighting().lightMapDivisor = 1;
	const auto lamp = registry.Create();
	registry.Add<engine::graphics::Transform>(lamp, engine::graphics::Transform{.position = {30.0f, 22.0f}});
	registry.Add<engine::graphics::Light>(lamp, engine::graphics::Light{.radius = 16.0f, .falloff = engine::graphics::LightFalloff::Linear});

	renderer.Clear(0, 0, 0);
	renderer2d.Draw(renderer, registry, 1.0f);
	CHECK(renderer2d.LightCount() == 1);
	picture = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(picture.IsEmpty());
	CHECK(picture.At(30, 22).r >= 90);         // lit: close to the floor's 100
	CHECK(picture.At(5, 40) == Rgba{0, 0, 0, 255}); // far from the light: dark
	CHECK(picture.At(12, 12).r <= 70); // the additive box is in the dark too
	CHECK(picture.At(63, 33) == Rgba{255, 0, 0, 255}); // HUD unlit

	// Switched off again: as before.
	renderer2d.Lighting().enabled = false;
	renderer.Clear(0, 0, 0);
	renderer2d.Draw(renderer, registry, 1.0f);
	picture = renderer.ReadLogicalPixels();
	CHECK(picture.At(5, 40) == Rgba{100, 100, 100, 255});
}

TEST_CASE("A Renderer2D can read its lighting from another object", "[window][light]")
{
	using engine::graphics::Image;
	using engine::graphics::Rgba;
	Window window("test", 320, 180);
	if (!window.IsValid()) SKIP("no offscreen video driver");
	Renderer renderer(window, 81, 45, Scaling::Integer); // an odd width: the light map is rounded up
	if (!renderer.IsValid()) SKIP("no renderer");
	engine::graphics::Renderer2D renderer2d(engine::graphics::Camera{.logicalWidth = 81, .logicalHeight = 45});
	engine::ecs::Registry registry;
	engine::graphics::Lighting shared{.enabled = true, .ambient = {0, 0, 0}};
	renderer2d.UseLighting(shared);
	CHECK(&renderer2d.Lighting() == &shared);
	renderer.Clear(200, 200, 200);
	renderer2d.Draw(renderer, registry, 1.0f);
	Image picture = renderer.ReadLogicalPixels();
	REQUIRE_FALSE(picture.IsEmpty());
	CHECK(picture.At(40, 20) == Rgba{0, 0, 0, 255}); // all dark, with no lights
	renderer2d.UseOwnLighting();
	CHECK(&renderer2d.Lighting() != &shared);
	CHECK_FALSE(renderer2d.Lighting().enabled);
}
