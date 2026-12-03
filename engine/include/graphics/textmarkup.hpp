#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/color.hpp"
#include "graphics/font.hpp"

namespace engine::graphics
{
	// Inline markup for dialogue and other styled text. Tags are written in braces:
	//
	//     {c:FF8000}orange{/c}   colour (six hex digits) for the text up to {/c}, or the end
	//     {p:0.5}                a pause of that many seconds before the next character is revealed
	//     {pg}                   a page break: dialogue starts a new box here
	//     {{                     a literal {
	//
	// Anything else that starts with { (a malformed or unknown tag) is left in the text as written, so
	// text that was never meant as markup survives. Offsets below are in bytes of the plain text, which
	// is the text with the tags removed; they always fall between characters.
	struct ColorSpan
	{
		std::size_t begin = 0;
		std::size_t end = 0;
		Color color{};
	};

	struct TextPause
	{
		std::size_t offset = 0; // the pause comes before the character at this offset
		float seconds = 0;
		std::size_t pageBreaksBefore = 0; // how many {pg} came before it, so a pause just before a {pg} is told from one after
	};

	struct MarkupText
	{
		std::string text{};              // the plain text
		std::vector<ColorSpan> colors{}; // in order, not overlapping (a new {c:} closes the previous one)
		std::vector<TextPause> pauses{}; // in order
		std::vector<std::size_t> pageBreaks{};
	};

	[[nodiscard]] MarkupText ParseMarkup(std::string_view source);

	// The colour of the character at offset: its span's, else fallback.
	[[nodiscard]] Color ColorAt(const MarkupText& markup, std::size_t offset, Color fallback) noexcept;

	// The part of markup from begin to end (offsets in its plain text), with offsets rebased to start at 0.
	// Page breaks are dropped.
	[[nodiscard]] MarkupText SliceMarkup(const MarkupText& markup, std::size_t begin, std::size_t end);

	// The markup as source text again: parsing the result gives the same MarkupText (page breaks included),
	// except that pauses are written to a hundredth of a second.
	[[nodiscard]] std::string ToMarkupSource(const MarkupText& markup);

	struct ColoredGlyphQuad
	{
		GlyphQuad quad{};
		Color color{};
	};

	// As LayoutText for markup.text, with each glyph's colour (fallback where no span covers it). Only
	// characters that start before visibleBytes are laid out, so a typewriter reveal is one number; the
	// layout of what shows does not change as more is revealed, since wrapping uses the whole text.
	void LayoutMarkupText(const BitmapFont& font, const MarkupText& markup, Position origin, int scale, int wrapWidth,
	                      Align align, Color fallback, std::size_t visibleBytes,
	                      std::vector<ColoredGlyphQuad>& quads);
} // namespace engine::graphics
