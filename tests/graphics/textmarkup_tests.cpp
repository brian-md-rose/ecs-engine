#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "graphics/textmarkup.hpp"

namespace
{
	using engine::graphics::Color;
	using engine::graphics::ParseMarkup;

	[[nodiscard]] engine::graphics::BitmapFont Font()
	{
		engine::graphics::BitmapFont font;
		font.advance = 6;
		font.lineHeight = 8;
		for (const char c : std::string("ABCDE"))
			font.SetGlyph(c, {.x = c, .y = 0, .width = 5, .height = 7});
		return font;
	}
} // namespace

TEST_CASE("Plain text parses to itself", "[graphics][markup]")
{
	const auto markup = ParseMarkup("Hello there");
	CHECK(markup.text == "Hello there");
	CHECK(markup.colors.empty());
	CHECK(markup.pauses.empty());
	CHECK(markup.pageBreaks.empty());
}

TEST_CASE("Colour tags colour a span, and an open one runs to the end", "[graphics][markup]")
{
	const auto markup = ParseMarkup("a{c:FF8000}bc{/c}d{c:0000ff}e");
	CHECK(markup.text == "abcde");
	REQUIRE(markup.colors.size() == 2);
	CHECK(markup.colors[0].begin == 1);
	CHECK(markup.colors[0].end == 3);
	CHECK(markup.colors[0].color.r == 255);
	CHECK(markup.colors[0].color.g == 128);
	CHECK(markup.colors[0].color.b == 0);
	CHECK(markup.colors[1].begin == 4);
	CHECK(markup.colors[1].end == 5);
	CHECK(markup.colors[1].color.b == 255);

	const Color fallback{1, 2, 3};
	CHECK(engine::graphics::ColorAt(markup, 0, fallback).r == 1);
	CHECK(engine::graphics::ColorAt(markup, 1, fallback).r == 255);
	CHECK(engine::graphics::ColorAt(markup, 3, fallback).r == 1);
}

TEST_CASE("A new colour closes the one before it, and an empty span is dropped", "[graphics][markup]")
{
	const auto markup = ParseMarkup("{c:FF0000}ab{c:00FF00}cd{/c}{c:0000FF}{/c}");
	CHECK(markup.text == "abcd");
	REQUIRE(markup.colors.size() == 2);
	CHECK(markup.colors[0].end == 2);
	CHECK(markup.colors[1].begin == 2);
}

TEST_CASE("Pauses and page breaks are recorded at their place in the plain text", "[graphics][markup]")
{
	const auto markup = ParseMarkup("ab{p:0.5}cd{pg}ef{p:2}");
	CHECK(markup.text == "abcdef");
	REQUIRE(markup.pauses.size() == 2);
	CHECK(markup.pauses[0].offset == 2);
	CHECK(markup.pauses[0].seconds == 0.5f);
	CHECK(markup.pauses[1].offset == 6);
	CHECK(markup.pauses[1].seconds == 2.0f);
	REQUIRE(markup.pageBreaks.size() == 1);
	CHECK(markup.pageBreaks[0] == 4);
}

TEST_CASE("{{ is a brace, and a tag that is not understood stays as written", "[graphics][markup]")
{
	CHECK(ParseMarkup("a{{b").text == "a{b");
	CHECK(ParseMarkup("{{c:FF0000}").text == "{c:FF0000}");
	CHECK(ParseMarkup("{c:red}x").text == "{c:red}x");
	CHECK(ParseMarkup("{c:FF00}x").text == "{c:FF00}x");
	CHECK(ParseMarkup("{p:abc}x").text == "{p:abc}x");
	CHECK(ParseMarkup("{unknown}x").text == "{unknown}x");
	CHECK(ParseMarkup("open { never closed").text == "open { never closed");
	CHECK(ParseMarkup("{p:1.2.3}").text == "{p:1.2.3}");
}

TEST_CASE("UTF-8 passes through markup untouched", "[graphics][markup][utf8]")
{
	const auto markup = ParseMarkup("{c:FF0000}\xD0\x96\xD0\x96{/c}\xC3\xA9");
	CHECK(markup.text == "\xD0\x96\xD0\x96\xC3\xA9");
	REQUIRE(markup.colors.size() == 1);
	CHECK(markup.colors[0].end == 4);
}

TEST_CASE("SliceMarkup rebases colours and pauses to the slice", "[graphics][markup]")
{
	const auto markup = ParseMarkup("ab{c:FF0000}cd{p:1}ef{/c}gh");
	const auto slice = engine::graphics::SliceMarkup(markup, 3, 7);
	CHECK(slice.text == "defg");
	REQUIRE(slice.colors.size() == 1);
	CHECK(slice.colors[0].begin == 0);
	CHECK(slice.colors[0].end == 3);
	REQUIRE(slice.pauses.size() == 1);
	CHECK(slice.pauses[0].offset == 1);
}

TEST_CASE("ToMarkupSource parses back to the same markup", "[graphics][markup]")
{
	for (const char* source : {"plain", "a{c:FF8000}bc{/c}d", "{c:FF0000}ab{c:00FF00}cd{/c}", "x{{y}} {p:0.25}z",
	                           "one{pg}two{p:1.50}three", "{c:123456}\xD0\x96{/c}"})
	{
		INFO(source);
		const auto first = ParseMarkup(source);
		const auto second = ParseMarkup(engine::graphics::ToMarkupSource(first));
		CHECK(second.text == first.text);
		CHECK(second.colors.size() == first.colors.size());
		for (std::size_t i = 0; i < first.colors.size() && i < second.colors.size(); ++i)
		{
			CHECK(second.colors[i].begin == first.colors[i].begin);
			CHECK(second.colors[i].end == first.colors[i].end);
			CHECK(second.colors[i].color.g == first.colors[i].color.g);
		}
		CHECK(second.pauses.size() == first.pauses.size());
		CHECK(second.pageBreaks == first.pageBreaks);
	}
}

TEST_CASE("LayoutMarkupText colours each glyph and reveals only the visible bytes", "[graphics][markup]")
{
	const auto markup = ParseMarkup("A{c:FF0000}B{/c}C");
	const Color white{255, 255, 255};
	std::vector<engine::graphics::ColoredGlyphQuad> quads;
	engine::graphics::LayoutMarkupText(Font(), markup, {0, 0}, 1, 0, engine::graphics::Align::Left, white, 100, quads);
	REQUIRE(quads.size() == 3);
	CHECK(quads[0].color.g == 255);
	CHECK(quads[1].color.g == 0);
	CHECK(quads[2].color.g == 255);
	CHECK(quads[2].quad.screen.x == 12.0f);

	quads.clear();
	engine::graphics::LayoutMarkupText(Font(), markup, {0, 0}, 1, 0, engine::graphics::Align::Left, white, 2, quads);
	CHECK(quads.size() == 2);
	quads.clear();
	engine::graphics::LayoutMarkupText(Font(), markup, {0, 0}, 1, 0, engine::graphics::Align::Left, white, 0, quads);
	CHECK(quads.empty());
}

TEST_CASE("Revealing text does not move what is already shown", "[graphics][markup]")
{
	// "ABC DE" wrapped to 3 characters: the second line starts at DE whether or not it is visible yet.
	const auto markup = ParseMarkup("ABC DE");
	std::vector<engine::graphics::ColoredGlyphQuad> some;
	std::vector<engine::graphics::ColoredGlyphQuad> all;
	const Color white{};
	engine::graphics::LayoutMarkupText(Font(), markup, {0, 0}, 1, 18, engine::graphics::Align::Left, white, 5, some);
	engine::graphics::LayoutMarkupText(Font(), markup, {0, 0}, 1, 18, engine::graphics::Align::Left, white, 6, all);
	REQUIRE(some.size() == 4);
	REQUIRE(all.size() == 5);
	CHECK(some[3].quad.screen.y == all[3].quad.screen.y);
	CHECK(some[3].quad.screen.y == 8.0f);
}

TEST_CASE("A huge pause is cut to an hour and still writes back", "[graphics][markup]")
{
	const auto markup = ParseMarkup("a{p:99999999}b");
	REQUIRE(markup.pauses.size() == 1);
	CHECK(markup.pauses[0].seconds == 3600.0f);
	CHECK(engine::graphics::ToMarkupSource(markup) == "a{p:3600.00}b");
}

TEST_CASE("A markup colour tag keeps the alpha of the text's own colour", "[graphics][markup]")
{
	const auto markup = engine::graphics::ParseMarkup("a{c:FF0000}b{/c}");
	const engine::graphics::Color fallback{1, 2, 3, 77};
	CHECK(engine::graphics::ColorAt(markup, 0, fallback).a == 77);
	const auto tagged = engine::graphics::ColorAt(markup, 1, fallback);
	CHECK(tagged.r == 255);
	CHECK(tagged.a == 77);
}
