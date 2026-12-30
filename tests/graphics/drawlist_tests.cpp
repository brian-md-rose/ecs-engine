#include <array>
#include <span>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "ecs/registry.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/drawlist.hpp"
#include "graphics/shape.hpp"
#include "graphics/sprite.hpp"
#include "ui/ninepatch.hpp"

namespace
{
	using namespace engine::graphics;
	using engine::ecs::Registry;

	constexpr Camera kScreen{.logicalWidth = 320, .logicalHeight = 180};

	BatchSettings Settings(const DrawList& list, const BitmapFont* font = nullptr)
	{
		return BatchSettings{.camera = kScreen,
		                     .atlasWidth = 64,
		                     .atlasHeight = 32,
		                     .solid = {.x = 1, .y = 1, .width = 1, .height = 1},
		                     .font = font,
		                     .screen = &list};
	}

	BitmapFont TestFont()
	{
		BitmapFont font;
		font.SetGlyph('H', {.x = 30, .y = 0, .width = 5, .height = 7});
		font.SetGlyph('I', {.x = 36, .y = 0, .width = 5, .height = 7});
		return font;
	}
} // namespace

TEST_CASE("A rectangle in the draw list is a box at the screen position, with no entity", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddRect({10.0f, 20.0f}, 30, 8, {200, 100, 50});
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 1);
	REQUIRE(batch.Vertices().size() == 4);
	CHECK(batch.Vertices()[0].position.x == 10.0f);
	CHECK(batch.Vertices()[0].position.y == 20.0f);
	CHECK(batch.Vertices()[2].position.x == 40.0f);
	CHECK(batch.Vertices()[2].position.y == 28.0f);
	CHECK(batch.Vertices()[0].color.r == 200);
	CHECK(registry.EntityCount() == 0);
}

TEST_CASE("The camera does not move or zoom the draw list", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddRect({10.0f, 20.0f}, 30, 8, {});
	DrawBatch batch;
	BatchSettings settings = Settings(list);
	settings.camera.position = {100.0f, 50.0f};
	settings.camera.zoom = 3;
	batch.Build(registry, settings);
	REQUIRE(batch.Vertices().size() == 4);
	CHECK(batch.Vertices()[0].position.x == 10.0f);
	CHECK(batch.Vertices()[2].position.x == 40.0f);
}

TEST_CASE("Draw list items sit by layer, above the entities of the same layer, in the order added", "[graphics][drawlist]")
{
	Registry registry;
	const auto entity = registry.Create();
	registry.Add<Transform>(entity, Position{0.0f, 0.0f});
	registry.Add<Shape>(entity, Shape{.width = 4.0f, .height = 4.0f, .color = {1, 0, 0}, .layer = 3});
	DrawList list;
	list.AddRect({0.0f, 0.0f}, 4, 4, {2, 0, 0}, 3);
	list.AddRect({0.0f, 0.0f}, 4, 4, {3, 0, 0}, 3);
	list.AddRect({0.0f, 0.0f}, 4, 4, {4, 0, 0}, 1);
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 4);
	// Layer 1 first, then layer 3: the entity, then the list's two in order.
	CHECK(batch.Vertices()[0].color.r == 4);
	CHECK(batch.Vertices()[4].color.r == 1);
	CHECK(batch.Vertices()[8].color.r == 2);
	CHECK(batch.Vertices()[12].color.r == 3);
}

TEST_CASE("A sprite in the draw list shows its part of the atlas, at its size or stretched", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddSprite({.x = 16, .y = 0, .width = 8, .height = 8}, {50.0f, 60.0f});
	list.AddSprite({.x = 16, .y = 0, .width = 8, .height = 8}, {100.0f, 60.0f}, {}, 0, 24, 16);
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 2);
	CHECK(batch.Vertices()[2].position.x == 58.0f);
	CHECK(batch.Vertices()[2].position.y == 68.0f);
	CHECK(batch.Vertices()[6].position.x == 124.0f);
	CHECK(batch.Vertices()[6].position.y == 76.0f);
	CHECK(batch.Vertices()[0].uv.x == 16.0f / 64.0f);
}

TEST_CASE("Text in the draw list lays out a glyph quad per character", "[graphics][drawlist]")
{
	Registry registry;
	const BitmapFont font = TestFont();
	DrawList list;
	list.AddText("HI", {10.0f, 10.0f}, {.color = {9, 9, 9}, .layer = 2});
	DrawBatch batch;
	batch.Build(registry, Settings(list, &font));
	REQUIRE(batch.ItemCount() == 2);
	CHECK(batch.Vertices()[0].position.x == 10.0f);
	CHECK(batch.Vertices()[0].color.r == 9);

	// Without a font the text is skipped, as a Text entity is.
	DrawBatch bare;
	bare.Build(registry, Settings(list));
	CHECK(bare.ItemCount() == 0);
}

TEST_CASE("A clip applies to what is added inside it and narrows inside another", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddRect({0.0f, 0.0f}, 10, 10, {}, 0); // unclipped
	list.PushClip({.x = 0, .y = 0, .width = 100, .height = 100});
	list.PushClip({.x = 50, .y = 50, .width = 100, .height = 100});
	list.AddRect({60.0f, 60.0f}, 10, 10, {}, 0); // clipped to (50,50)-(100,100)
	list.AddRect({10.0f, 10.0f}, 10, 10, {}, 0); // outside the narrowed clip: not drawn
	list.PopClip();
	list.AddRect({20.0f, 20.0f}, 10, 10, {}, 0); // inside the outer clip only
	list.PopClip();
	list.AddRect({200.0f, 100.0f}, 10, 10, {}, 0); // unclipped again

	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 4);
	REQUIRE(batch.Runs().size() == 4);
	CHECK_FALSE(batch.Runs()[0].clipped);
	CHECK(batch.Runs()[1].clipped);
	CHECK(batch.Runs()[1].clip == PixelRect{.x = 50, .y = 50, .width = 50, .height = 50});
	CHECK(batch.Runs()[2].clip == PixelRect{.x = 0, .y = 0, .width = 100, .height = 100});
	CHECK_FALSE(batch.Runs()[3].clipped);
}

TEST_CASE("Clear forgets everything, including a clip left open", "[graphics][drawlist]")
{
	DrawList list;
	list.PushClip({.x = 0, .y = 0, .width = 10, .height = 10});
	list.AddRect({0.0f, 0.0f}, 5, 5, {});
	list.Clear();
	CHECK(list.Empty());
	list.AddRect({0.0f, 0.0f}, 5, 5, {});
	CHECK_FALSE(list.Items()[0].clipped);
}

TEST_CASE("A panel in the draw list is nine pieces that fill its size", "[graphics][drawlist]")
{
	engine::ui::NinePatch patch;
	patch.source = {.x = 0, .y = 8, .width = 12, .height = 12};
	patch.left = patch.right = patch.top = patch.bottom = 4;
	patch.width = 60;
	patch.height = 30;
	patch.layer = 5;
	DrawList list;
	engine::ui::AddPanel(list, patch, {100.0f, 40.0f});
	REQUIRE(list.Size() == 9);
	int area = 0;
	for (const DrawList::Item& item : list.Items())
	{
		CHECK(item.kind == DrawList::Kind::Sprite);
		CHECK(item.layer == 5);
		CHECK(item.at.x >= 100.0f);
		CHECK(item.at.y >= 40.0f);
		CHECK(item.at.x + static_cast<float>(item.width) <= 160.0f);
		CHECK(item.at.y + static_cast<float>(item.height) <= 70.0f);
		area += item.width * item.height;
	}
	CHECK(area == 60 * 30);
}

TEST_CASE("Text with an outline and a shadow draws them under the text, in their colours", "[graphics][drawlist]")
{
	Registry registry;
	const BitmapFont font = TestFont();
	DrawList list;
	list.AddText("H", {10.0f, 10.0f},
	             {.color = {9, 9, 9},
	              .shadowColor = {1, 2, 3},
	              .shadowX = 2,
	              .shadowY = 3,
	              .outlineColor = {4, 5, 6},
	              .outlineWidth = 1});
	DrawBatch batch;
	batch.Build(registry, Settings(list, &font));
	// 8 outline copies, 1 shadow, then the text itself on top.
	REQUIRE(batch.ItemCount() == 10);
	CHECK(batch.Vertices()[0].color.r == 4);
	CHECK(batch.Vertices()[0].position.x == 9.0f);
	CHECK(batch.Vertices()[0].position.y == 9.0f);
	CHECK(batch.Vertices()[8 * 4].color.r == 1);
	CHECK(batch.Vertices()[8 * 4].position.x == 12.0f);
	CHECK(batch.Vertices()[8 * 4].position.y == 13.0f);
	CHECK(batch.Vertices()[9 * 4].color.r == 9);
	CHECK(batch.Vertices()[9 * 4].position.x == 10.0f);
}

TEST_CASE("Alpha in a colour reaches the vertices, and a tint multiplies it", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddRect({0.0f, 0.0f}, 4, 4, {10, 20, 30, 100});
	list.AddSprite({.x = 16, .y = 0, .width = 8, .height = 8}, {50.0f, 60.0f}, {255, 255, 255, 128});
	list.AddSprite({.x = 16, .y = 0, .width = 8, .height = 8}, {70.0f, 60.0f});
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 3);
	CHECK(batch.Vertices()[0].color.a == 100);
	CHECK(batch.Vertices()[4].color.a == 128);
	CHECK(batch.Vertices()[8].color.a == 255);
}

TEST_CASE("A depth sorts items within a layer, after those without one, and keeps the order of equal depths",
          "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddRect({0.0f, 0.0f}, 4, 4, {50, 0, 0}, 1, 5.0f);
	list.AddRect({0.0f, 0.0f}, 4, 4, {10, 0, 0}, 1, 1.0f);
	list.AddRect({0.0f, 0.0f}, 4, 4, {1, 0, 0}, 1); // no depth: first in the layer
	list.AddRect({0.0f, 0.0f}, 4, 4, {31, 0, 0}, 1, 3.0f);
	list.AddRect({0.0f, 0.0f}, 4, 4, {32, 0, 0}, 1, 3.0f); // equal depth: after the one added before it
	list.AddRect({0.0f, 0.0f}, 4, 4, {99, 0, 0}, 0, 100.0f); // a lower layer is under all of them whatever its depth
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 6);
	const std::array<int, 6> expected{99, 1, 10, 31, 32, 50};
	for (std::size_t i = 0; i < expected.size(); ++i) CHECK(batch.Vertices()[i * 4].color.r == expected[i]);
}

TEST_CASE("A depth sorts sprites and text with the rest of the layer", "[graphics][drawlist]")
{
	Registry registry;
	const BitmapFont font = TestFont();
	DrawList list;
	list.AddText("H", {0.0f, 0.0f}, {.color = {7, 0, 0}, .depth = 4.0f});
	list.AddSprite({.x = 16, .y = 0, .width = 8, .height = 8}, {0.0f, 0.0f}, {5, 0, 0}, 0, 0, 0, false, 2.0f);
	list.AddRect({0.0f, 0.0f}, 4, 4, {3, 0, 0}, 0, 6.0f);
	DrawBatch batch;
	batch.Build(registry, Settings(list, &font));
	REQUIRE(batch.ItemCount() == 3);
	CHECK(batch.Vertices()[0].color.r == 5);
	CHECK(batch.Vertices()[4].color.r == 7);
	CHECK(batch.Vertices()[8].color.r == 3);
}

TEST_CASE("Triangles, quads and polygons are filled shapes with free corners", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddTriangle({10.0f, 10.0f}, {30.0f, 10.0f}, {20.0f, 30.0f}, {1, 2, 3, 200}, 2);
	list.AddQuad({0.0f, 0.0f}, {8.0f, 2.0f}, {10.0f, 9.0f}, {1.0f, 8.0f}, {4, 5, 6});
	const std::array<Position, 5> pentagon{Position{20.0f, 0.0f}, {30.0f, 8.0f}, {26.0f, 20.0f}, {14.0f, 20.0f},
	                                       {10.0f, 8.0f}};
	list.AddPolygon(pentagon, {7, 8, 9}, 1);
	list.AddPolygon(std::span<const Position>(pentagon).first(2), {1, 1, 1}); // too few corners: nothing
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 3);

	// Drawn in layer order: the quad (0), the pentagon (1), the triangle (2).
	REQUIRE(batch.Vertices().size() == 4 + 5 + 3);
	CHECK(batch.Vertices()[0].color.r == 4);
	CHECK(batch.Vertices()[1].position.x == 8.0f);
	CHECK(batch.Vertices()[3].position.y == 8.0f);
	CHECK(batch.Vertices()[4].color.r == 7);
	CHECK(batch.Vertices()[9].color.r == 1);
	CHECK(batch.Vertices()[9].color.a == 200);
	CHECK(batch.Vertices()[11].position.y == 30.0f);

	// A quad is 2 triangles, a pentagon 3, a triangle 1: three indices each.
	CHECK(batch.Indices().size() == (2 + 3 + 1) * 3);
	CHECK(batch.Indices()[0] == 0);
	CHECK(batch.Indices()[1] == 1);
	CHECK(batch.Indices()[2] == 2);
	CHECK(batch.Indices()[3] == 0);
	CHECK(batch.Indices()[4] == 2);
	CHECK(batch.Indices()[5] == 3);
	CHECK(batch.Indices()[6] == 4);
	CHECK(batch.Indices()[7] == 5);
	CHECK(batch.Indices()[8] == 6);
}

TEST_CASE("A polygon off screen is skipped, and one in a clip is clipped", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddTriangle({-50.0f, -50.0f}, {-40.0f, -50.0f}, {-45.0f, -40.0f}, {1, 1, 1});
	list.PushClip({.x = 0, .y = 0, .width = 8, .height = 8});
	list.AddTriangle({1.0f, 1.0f}, {5.0f, 1.0f}, {3.0f, 5.0f}, {2, 2, 2});
	list.PopClip();
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 1);
	REQUIRE(batch.Runs().size() == 1);
	CHECK(batch.Runs()[0].clipped);
	CHECK(batch.Runs()[0].clip.width == 8);
}

TEST_CASE("A polygon sorts by depth and is kept when it only partly overlaps the view", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	list.AddTriangle({0.0f, 0.0f}, {4.0f, 0.0f}, {2.0f, 4.0f}, {9, 0, 0}, 0, 7.0f);
	list.AddTriangle({0.0f, 0.0f}, {4.0f, 0.0f}, {2.0f, 4.0f}, {3, 0, 0}, 0, 1.0f);
	list.AddRect({0.0f, 0.0f}, 4, 4, {1, 0, 0}); // no depth: first
	list.AddTriangle({-3.0f, -3.0f}, {2.0f, -3.0f}, {-3.0f, 2.0f}, {5, 0, 0}, 0, 4.0f); // hangs off the corner
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 4);
	const std::array<int, 4> expected{1, 3, 5, 9};
	std::array<int, 4> seen{};
	// The rect has 4 vertices; each triangle 3, in drawing order.
	seen[0] = batch.Vertices()[0].color.r;
	seen[1] = batch.Vertices()[4].color.r;
	seen[2] = batch.Vertices()[7].color.r;
	seen[3] = batch.Vertices()[10].color.r;
	CHECK(seen == expected);
}

TEST_CASE("Flat and outline sprites use their own runs, and the outline reaches one pixel further", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	const PixelRect source{.x = 16, .y = 4, .width = 8, .height = 8};
	list.AddSprite(source, {10.0f, 10.0f});
	list.AddSprite(source, {30.0f, 10.0f}, {255, 255, 255}, 0, 0, 0, false, kNoDepth, SpriteLook::Flat);
	list.AddSprite(source, {50.0f, 60.0f}, {1, 2, 3}, 0, 0, 0, false, kNoDepth, SpriteLook::Outline);
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 3);
	REQUIRE(batch.Runs().size() == 3);
	CHECK(batch.Runs()[0].look == SpriteLook::Normal);
	CHECK(batch.Runs()[1].look == SpriteLook::Flat);
	CHECK(batch.Runs()[2].look == SpriteLook::Outline);

	// The flat one is the same box as a normal sprite; the outline's is a pixel bigger on every side, and its
	// part of the atlas too.
	CHECK(batch.Vertices()[4].position.x == 30.0f);
	CHECK(batch.Vertices()[6].position.x == 38.0f);
	CHECK(batch.Vertices()[8].position.x == 49.0f);
	CHECK(batch.Vertices()[8].position.y == 59.0f);
	CHECK(batch.Vertices()[10].position.x == 59.0f);
	CHECK(batch.Vertices()[10].position.y == 69.0f);
	CHECK(batch.Vertices()[8].uv.x == 15.0f / 64.0f);
	CHECK(batch.Vertices()[10].uv.x == 25.0f / 64.0f);
	CHECK(batch.Vertices()[8].color.r == 1);
}

TEST_CASE("An outline sprite can be stretched, sits at the atlas edge, or hangs just off screen", "[graphics][drawlist]")
{
	Registry registry;
	DrawList list;
	// Stretched to twice its size: the outline is one picture pixel, which is two screen pixels.
	list.AddSprite({.x = 16, .y = 4, .width = 8, .height = 8}, {50.0f, 60.0f}, {1, 2, 3}, 0, 16, 16, false, kNoDepth,
	               SpriteLook::Outline);
	// At the atlas's top-left corner there is no pixel to spare, so the outline does not grow that way.
	list.AddSprite({.x = 0, .y = 0, .width = 8, .height = 8}, {10.0f, 10.0f}, {1, 2, 3}, 0, 0, 0, false, kNoDepth,
	               SpriteLook::Outline);
	// Just off the left of the screen, but its outline reaches in.
	list.AddSprite({.x = 16, .y = 4, .width = 8, .height = 8}, {-8.0f, 20.0f}, {1, 2, 3}, 0, 0, 0, false, kNoDepth,
	               SpriteLook::Outline);
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 3);
	CHECK(batch.Vertices()[0].position.x == 48.0f);
	CHECK(batch.Vertices()[2].position.x == 50.0f + 16.0f + 2.0f);
	CHECK(batch.Vertices()[4].position.x == 10.0f);
	CHECK(batch.Vertices()[4].position.y == 10.0f);
	CHECK(batch.Vertices()[6].position.x == 18.0f);
	CHECK(batch.Vertices()[8].position.x == -9.0f);
}

TEST_CASE("A textured quad puts the texture's source rectangle on four free corners", "[graphics][drawlist][texturedquad]")
{
	Registry registry;
	DrawList list;
	const QuadTexture sheet{.id = 7, .width = 4096, .height = 2048};
	// A diamond: top-left, top-right, bottom-right, bottom-left of the source land on these.
	list.AddTexturedQuad(sheet, {Position{50.0f, 10.0f}, {70.0f, 30.0f}, {50.0f, 50.0f}, {30.0f, 30.0f}},
	                     {.x = 1024, .y = 512, .width = 512, .height = 256}, {10, 20, 30, 128}, 3);
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 1);
	REQUIRE(batch.Vertices().size() == 4);

	// Corner order and their coordinates in the texture's own size, not the atlas's.
	CHECK(batch.Vertices()[0].position.x == 50.0f);
	CHECK(batch.Vertices()[0].position.y == 10.0f);
	CHECK(batch.Vertices()[2].position.y == 50.0f);
	CHECK(batch.Vertices()[3].position.x == 30.0f);
	CHECK(batch.Vertices()[0].uv.x == 0.25f);
	CHECK(batch.Vertices()[0].uv.y == 0.25f);
	CHECK(batch.Vertices()[1].uv.x == 0.375f);
	CHECK(batch.Vertices()[2].uv.y == 0.375f);
	CHECK(batch.Vertices()[3].uv.x == 0.25f);
	CHECK(batch.Vertices()[0].color.b == 30);
	CHECK(batch.Vertices()[0].color.a == 128);
	REQUIRE(batch.Runs().size() == 1);
	CHECK(batch.Runs()[0].texture == 7);
	CHECK(batch.Indices().size() == 6);
}

TEST_CASE("A textured quad does not need an atlas", "[graphics][drawlist][texturedquad]")
{
	Registry registry;
	DrawList list;
	list.AddTexturedQuad({.id = 2, .width = 64, .height = 64}, {Position{0.0f, 0.0f}, {8.0f, 0.0f}, {8.0f, 8.0f}, {0.0f, 8.0f}},
	                     {.x = 0, .y = 0, .width = 64, .height = 64});
	DrawBatch batch;
	batch.Build(registry, BatchSettings{.camera = kScreen, .screen = &list});
	CHECK(batch.ItemCount() == 1);
	CHECK(batch.Runs().size() == 1);
}

TEST_CASE("The run changes with the texture, in layer order", "[graphics][drawlist][texturedquad]")
{
	Registry registry;
	DrawList list;
	const std::array<Position, 4> box{Position{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 4.0f}, {0.0f, 4.0f}};
	const PixelRect whole{.x = 0, .y = 0, .width = 16, .height = 16};
	// Added out of order: texture 1 on layers 0 and 2, texture 2 and a plain rectangle on layer 1.
	list.AddTexturedQuad({.id = 1, .width = 16, .height = 16}, box, whole, {}, 2);
	list.AddTexturedQuad({.id = 2, .width = 16, .height = 16}, box, whole, {}, 1);
	list.AddRect({10.0f, 10.0f}, 4, 4, {1, 2, 3}, 1);
	list.AddTexturedQuad({.id = 1, .width = 16, .height = 16}, box, whole, {}, 0);
	list.AddTexturedQuad({.id = 1, .width = 16, .height = 16}, box, whole, {}, 0); // joins the run before it
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.Runs().size() == 4);
	CHECK(batch.Runs()[0].texture == 1);
	CHECK(batch.Runs()[0].indexCount == 12); // the two on layer 0
	CHECK(batch.Runs()[1].texture == 2);     // layer 1 keeps the order added: the textured quad, then the rectangle
	CHECK(batch.Runs()[2].texture == 0);     // the rectangle samples the atlas
	CHECK(batch.Runs()[3].texture == 1);
}

TEST_CASE("A textured quad is clipped, culled and ignored when empty", "[graphics][drawlist][texturedquad]")
{
	Registry registry;
	DrawList list;
	const QuadTexture sheet{.id = 3, .width = 32, .height = 32};
	const PixelRect whole{.x = 0, .y = 0, .width = 32, .height = 32};
	list.AddTexturedQuad(sheet, {Position{-90.0f, -90.0f}, {-80.0f, -90.0f}, {-80.0f, -80.0f}, {-90.0f, -80.0f}},
	                     whole); // off screen
	list.AddTexturedQuad({}, {Position{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 4.0f}, {0.0f, 4.0f}}, whole); // no texture
	list.AddTexturedQuad(sheet, {Position{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 4.0f}, {0.0f, 4.0f}},
	                     {.x = 0, .y = 0, .width = 0, .height = 32}); // empty source
	list.PushClip({.x = 0, .y = 0, .width = 8, .height = 8});
	list.AddTexturedQuad(sheet, {Position{1.0f, 1.0f}, {5.0f, 1.0f}, {5.0f, 5.0f}, {1.0f, 5.0f}}, whole);
	list.PopClip();
	DrawBatch batch;
	batch.Build(registry, Settings(list));
	REQUIRE(batch.ItemCount() == 1);
	REQUIRE(batch.Runs().size() == 1);
	CHECK(batch.Runs()[0].clipped);
	CHECK(batch.Runs()[0].texture == 3);
}
