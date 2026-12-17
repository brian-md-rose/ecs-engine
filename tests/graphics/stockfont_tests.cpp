#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "core/utf8.hpp"
#include "graphics/stockfont.hpp"

namespace
{
	using namespace engine::graphics;

	bool RowHasInk(const Image& image, int row)
	{
		for (int x = 0; x < image.Width(); ++x)
			if (image.At(x, row).a != 0) return true;
		return false;
	}

	bool SameImage(const Image& a, const Image& b)
	{
		for (int y = 0; y < a.Height(); ++y)
			for (int x = 0; x < a.Width(); ++x)
				if (!(a.At(x, y) == b.At(x, y))) return false;
		return true;
	}
} // namespace

TEST_CASE("The stock font has a picture for every printable ASCII character but the space", "[font][stock]")
{
	const PixelSheet sheet = StockFontSheet();
	CHECK(sheet.Find(" ") == nullptr);
	int ascii = 0;
	for (const SheetSprite& sprite : sheet.sprites)
		if (sprite.name.size() == 1) ++ascii;
	CHECK(ascii == 94);
	for (char c = '!'; c <= '~'; ++c)
	{
		const SheetSprite* sprite = sheet.Find(std::string(1, c));
		REQUIRE(sprite != nullptr);
		CHECK(sprite->image.Width() == kStockGlyphWidth);
		CHECK(sprite->image.Height() == kStockGlyphHeight);
		bool ink = false;
		for (int y = 0; y < sprite->image.Height(); ++y) ink = ink || RowHasInk(sprite->image, y);
		CHECK(ink);
	}
}

TEST_CASE("Every glyph is different from every other", "[font][stock]")
{
	const PixelSheet sheet = StockFontSheet();
	for (std::size_t i = 0; i < sheet.sprites.size(); ++i)
		for (std::size_t j = i + 1; j < sheet.sprites.size(); ++j)
			CHECK_FALSE(SameImage(sheet.sprites[i].image, sheet.sprites[j].image));
}

TEST_CASE("Lower-case letters are shorter than capitals, and g j p q y hang below the line", "[font][stock]")
{
	const PixelSheet sheet = StockFontSheet();
	const Image& capital = sheet.Find("A")->image;
	const Image& small = sheet.Find("a")->image;
	CHECK(RowHasInk(capital, 0));
	CHECK_FALSE(RowHasInk(small, 0));
	CHECK_FALSE(RowHasInk(small, 1));
	CHECK(RowHasInk(small, 2));
	CHECK(RowHasInk(sheet.Find("b")->image, 0)); // an ascender reaches the top
	for (const char c : std::string("gjpqy"))
		CHECK(RowHasInk(sheet.Find(std::string(1, c))->image, 8));
	for (const char c : std::string("abcdefhiklmnorstuvwxz"))
		CHECK_FALSE(RowHasInk(sheet.Find(std::string(1, c))->image, 8));
}

TEST_CASE("MakeStockFont gives a font and an atlas that lay text out", "[font][stock]")
{
	const StockFont stock = MakeStockFont();
	CHECK(stock.font.GlyphCount() == StockFontSheet().sprites.size());
	CHECK(stock.font.advance == kStockFontAdvance);
	CHECK(stock.font.Glyph('h') != nullptr);
	CHECK(stock.font.Glyph(' ') == nullptr);
	CHECK(stock.font.GlyphOrPlaceholder(static_cast<char32_t>(0x416)) == stock.font.Glyph('?')); // Cyrillic: not covered

	std::vector<GlyphQuad> quads;
	LayoutText(stock.font, "Hello, world", {0.0f, 0.0f}, 1, quads);
	CHECK(quads.size() == 11); // the space is a gap
	for (const GlyphQuad& quad : quads)
	{
		CHECK(quad.source.width == kStockGlyphWidth);
		CHECK(quad.source.x >= 0);
		CHECK(quad.source.x + quad.source.width <= stock.atlas.image.Width());
	}
	// The glyph for 'h' in the atlas holds the pixels of the sheet's 'h'.
	const PixelRect* h = stock.font.Glyph('h');
	const PixelSheet sheet = StockFontSheet();
	const Image& drawn = sheet.Find("h")->image;
	for (int y = 0; y < drawn.Height(); ++y)
		for (int x = 0; x < drawn.Width(); ++x)
			CHECK(stock.atlas.image.At(h->x + x, h->y + y) == drawn.At(x, y));
}

TEST_CASE("The stock font covers the Latin-1 letters and the punctuation Spanish and French need", "[font][stock]")
{
	const StockFont stock = MakeStockFont();
	// Every accented letter of Latin-1, ¡ ¿ « » ß, the typographic quotes and dashes, the ellipsis and the euro.
	const std::u32string wanted =
	    U"ÀÁÂÃÄÅÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝàáâãäåçèéêëìíîïñòóôõöùúûüýÿ¡¿«»ßÆæÐðØøÞþŒœŸ°±×÷£¥¢§µ¶·ªº¹²³´¨¸"
	    U"\u2018\u2019\u201A\u201C\u201D\u201E\u2013\u2014\u2026\u2022\u20AC";
	for (const char32_t c : wanted)
		CHECK(stock.font.Glyph(c) != nullptr);
	CHECK(stock.font.Glyph(static_cast<char32_t>(0x00A0)) == nullptr); // no-break space is not drawn
}

TEST_CASE("Accented letters keep the baseline of the letter they are made from", "[font][stock]")
{
	const PixelSheet sheet = StockFontSheet();
	const auto glyph = [&](const char* utf8) -> const Image&
	{
		return sheet.Find(utf8)->image;
	};
	// The lower-case accents sit above the x-height; the base letter still starts at row 2.
	CHECK(RowHasInk(glyph("\xC3\xA9"), 0)); // é
	CHECK(RowHasInk(glyph("\xC3\xA9"), 1));
	CHECK(RowHasInk(glyph("\xC3\xA9"), 6));
	CHECK_FALSE(RowHasInk(glyph("\xC3\xA9"), 7));
	// A capital keeps its bottom row on row 6 and puts the accent on row 0.
	CHECK(RowHasInk(glyph("\xC3\x89"), 0)); // É
	CHECK(RowHasInk(glyph("\xC3\x89"), 6));
	CHECK_FALSE(RowHasInk(glyph("\xC3\x89"), 7));
	// Ç and ç have a cedilla below the line; ñ and Ñ do not.
	CHECK(RowHasInk(glyph("\xC3\x87"), 8));
	CHECK(RowHasInk(glyph("\xC3\xA7"), 8));
	CHECK_FALSE(RowHasInk(glyph("\xC3\xB1"), 8));
	// í keeps the stem of i (rows 2 to 6) and swaps the dot for the accent.
	const Image& i = sheet.Find("i")->image;
	const Image& iAcute = glyph("\xC3\xAD"); // í
	CHECK_FALSE(SameImage(iAcute, i));
	for (int y = 2; y <= 8; ++y)
		for (int x = 0; x < i.Width(); ++x)
			CHECK(iAcute.At(x, y) == i.At(x, y));
}

TEST_CASE("Every accented capital and small letter keeps its baseline and shows its accent", "[font][stock]")
{
	const PixelSheet sheet = StockFontSheet();
	const auto has = [&](char32_t c) -> const Image&
	{
		std::string name;
		engine::core::AppendUtf8(name, c);
		return sheet.Find(name)->image;
	};
	// Latin-1 letters with an accent, not the ones drawn whole (Æ Ð × Ø Þ ß and their small forms, ÷).
	const auto drawnWhole = [](char32_t c)
	{ return c == 0xC6 || c == 0xD0 || c == 0xD7 || c == 0xD8 || c == 0xDE || c == 0xDF; };
	for (char32_t capital = 0xC0; capital <= 0xDD; ++capital)
	{
		if (drawnWhole(capital)) continue;
		const Image& big = has(capital);
		const Image& small = has(capital + 0x20);
		CHECK(RowHasInk(big, 6));
		if (capital != 0xC7) CHECK_FALSE(RowHasInk(big, 7));
		CHECK(RowHasInk(small, 6));
		if (capital != 0xC7) CHECK(RowHasInk(big, 0)); // the accent
		if (capital != 0xC7) CHECK((RowHasInk(small, 0) || RowHasInk(small, 1)));
		CHECK_FALSE(SameImage(big, small));
	}
}
