#pragma once
#include "graphics/atlas.hpp"
#include "graphics/font.hpp"
#include "graphics/pixelsheet.hpp"

// A font that comes with the engine, so a new game can show text (with lower-case letters) before it has drawn
// its own: the 94 printable ASCII characters in a 5 x 7 pixel face, with descenders on g, j, p, q and y, and most of Latin-1
// and the usual typographic punctuation (see below). The
// glyphs are white, as every font's are, and take the colour of the Text drawing them.
//
//     graphics::StockFont stock = graphics::MakeStockFont();
//     renderer2d.SetAtlas(std::move(stock.atlas));
//     renderer2d.SetFont(stock.font);
//
// A game that has its own sprites packs them with the font instead: StockFontSheet() is a PixelSheet whose sprites
// are named after their characters, so it goes through PackAtlas and GlyphNameCodePoint like any font sheet
// (docs/pixel-sheets.md). Beyond ASCII it has the accented letters of Latin-1 (À to ÿ, with Ÿ), Æ æ Ð ð Ø ø Þ þ ß Œ œ, ¡ ¿ « » ª º ° ± × ÷
// ¢ £ ¥ § µ ¶ · ¨ ´ ¸ ¹ ² ³, the quotes ‘ ’ ‚ “ ” „, the dashes – and —, •, … and €. Not covered: the no-break space,
// the soft hyphen, ¤ ¦ © ¬ ® ¯ ¼ ½ ¾, and anything outside Latin-1 (Greek, Cyrillic, other Latin letters): a game that
// needs those draws its own sprites, and a sprite of the same name replaces the stock glyph in a SpriteLibrary.
// At 5 x 9 the capitals with accents lose one row of height (the accent takes row 0), and – and — differ only in
// thickness.
namespace engine::graphics
{
	inline constexpr int kStockGlyphWidth = 5;
	inline constexpr int kStockGlyphHeight = 9;    // seven rows for capitals, two more for descenders
	inline constexpr int kStockFontAdvance = 6;    // pixels from one character to the next
	inline constexpr int kStockFontLineHeight = 10; // pixels from one line to the next

	// One sprite per character, named by it ("A", "g", "?", "é"): the printable ASCII ones first, then the rest. The
// space has none. Each
	// kStockGlyphWidth x kStockGlyphHeight, white on transparent.
	[[nodiscard]] PixelSheet StockFontSheet();

	// The stock font alone: an atlas of its glyphs and the BitmapFont that reads it. The placeholder is '?'.
	struct StockFont
	{
		Atlas atlas;
		BitmapFont font;
	};
	[[nodiscard]] StockFont MakeStockFont();
} // namespace engine::graphics
