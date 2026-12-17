#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "graphics/spritelibrary.hpp"
#include "graphics/stockfont.hpp"

namespace
{
	using namespace engine::graphics;

	Image Solid(int width, int height, std::uint8_t shade)
	{
		Image image(width, height);
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x) image.Set(x, y, Rgba{shade, shade, shade, 255});
		return image;
	}

	PixelSheet SheetOf(std::initializer_list<std::pair<std::string, Image>> sprites, int frames = 1)
	{
		PixelSheet sheet;
		for (const auto& [name, image] : sprites)
			sheet.sprites.push_back({.name = name,
			                         .frameWidth = image.Width() / frames,
			                         .frameHeight = image.Height(),
			                         .frames = frames,
			                         .image = image});
		return sheet;
	}
} // namespace

TEST_CASE("Sprites from several sheets are found by name in one atlas", "[sprites]")
{
	SpriteLibrary library;
	CHECK(library.Add(SheetOf({{"tree", Solid(16, 24, 10)}, {"rock", Solid(8, 8, 20)}}), "base.sheet") == 0);
	CHECK(library.Add(SheetOf({{"villager", Solid(16, 16, 30)}}), "npcs.sheet") == 0);
	CHECK(library.Count() == 3);
	CHECK(library.Has("rock"));
	CHECK_FALSE(library.Has("bush"));
	CHECK(library.Names() == std::vector<std::string>{"tree", "rock", "villager"});

	const auto tree = library.Region("tree");
	REQUIRE(tree);
	CHECK(tree->width == 16);
	CHECK(tree->height == 24);
	// The atlas holds the pixels at the region.
	CHECK(library.GetAtlas().image.At(tree->x, tree->y) == Rgba{10, 10, 10, 255});
	const auto villager = library.Region("villager");
	REQUIRE(villager);
	CHECK(library.GetAtlas().image.At(villager->x + 5, villager->y + 5) == Rgba{30, 30, 30, 255});

	CHECK_FALSE(library.Region("bush"));
	CHECK_FALSE(library.ClipOf("bush"));
	CHECK_FALSE(library.SpriteOf("bush"));
	CHECK(library.Source("rock") == "base.sheet");
	CHECK(library.Source("villager") == "npcs.sheet");
	CHECK(library.Source("bush").empty());
}

TEST_CASE("A later sheet overrides an earlier one by name and keeps its place", "[sprites]")
{
	SpriteLibrary library;
	library.Add(SheetOf({{"tree", Solid(16, 24, 10)}, {"rock", Solid(8, 8, 20)}}), "base.sheet");
	CHECK(library.Add(SheetOf({{"rock", Solid(10, 10, 99)}, {"flower", Solid(4, 4, 50)}}), "mod.sheet") == 1);
	CHECK(library.Count() == 3);
	CHECK(library.Names() == std::vector<std::string>{"tree", "rock", "flower"});
	CHECK(library.Source("rock") == "mod.sheet");
	CHECK(library.Source("tree") == "base.sheet");

	const auto rock = library.Region("rock");
	REQUIRE(rock);
	CHECK(rock->width == 10);
	CHECK(library.GetAtlas().image.At(rock->x, rock->y) == Rgba{99, 99, 99, 255});
}

TEST_CASE("Adding after the atlas was used packs it again", "[sprites]")
{
	SpriteLibrary library;
	library.Add("a", Solid(8, 8, 1));
	const auto first = library.Region("a");
	REQUIRE(first);
	CHECK_FALSE(library.Add("b", Solid(8, 8, 2)));
	CHECK(library.Add("a", Solid(12, 8, 3)));
	CHECK(library.Region("a")->width == 12);
	CHECK(library.Region("b"));
	CHECK(library.GetAtlas().regions.size() == 2);
}

TEST_CASE("A clip and a sprite come from the named sprite's frames", "[sprites]")
{
	SpriteLibrary library;
	library.Add(SheetOf({{"walk", Solid(24, 8, 40)}}, 3), "walk.sheet");
	const auto clip = library.ClipOf("walk", 0.2f, false);
	REQUIRE(clip);
	CHECK(clip->frames == 3);
	CHECK(clip->firstFrame.width == 8);
	CHECK(clip->firstFrame.height == 8);
	CHECK(clip->secondsPerFrame == 0.2f);
	CHECK_FALSE(clip->loop);
	CHECK(clip->firstFrame == *library.Region("walk"));

	const auto sprite = library.SpriteOf("walk");
	REQUIRE(sprite);
	CHECK(sprite->source == clip->firstFrame);
}

TEST_CASE("The stock font and a game's sheet can share a library", "[sprites][font]")
{
	SpriteLibrary library;
	library.Add(StockFontSheet(), "stock font");
	library.Add(SheetOf({{"hero", Solid(8, 8, 7)}}), "game.sheet");
	CHECK(library.Count() == StockFontSheet().sprites.size() + 1);
	CHECK(library.Has("A"));
	CHECK(library.Has("hero"));
	CHECK(library.Region("g")->height == kStockGlyphHeight);
}
