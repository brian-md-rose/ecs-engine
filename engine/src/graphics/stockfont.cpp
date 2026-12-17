#include "graphics/stockfont.hpp"

#include "core/utf8.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace engine::graphics
{
	namespace
	{
		constexpr char kFirst = '!';
		constexpr char kLast = '~';

		// The classic 5 x 7 face, one column per byte, left to right, bit 0 the top row, for '!' to '~'.
		constexpr std::array<std::array<std::uint8_t, 5>, 94> kColumns{{
		    {0x00, 0x00, 0x5F, 0x00, 0x00}, // !
		    {0x00, 0x07, 0x00, 0x07, 0x00}, // "
		    {0x14, 0x7F, 0x14, 0x7F, 0x14}, // #
		    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, // $
		    {0x23, 0x13, 0x08, 0x64, 0x62}, // %
		    {0x36, 0x49, 0x55, 0x22, 0x50}, // &
		    {0x00, 0x05, 0x03, 0x00, 0x00}, // '
		    {0x00, 0x1C, 0x22, 0x41, 0x00}, // (
		    {0x00, 0x41, 0x22, 0x1C, 0x00}, // )
		    {0x14, 0x08, 0x3E, 0x08, 0x14}, // *
		    {0x08, 0x08, 0x3E, 0x08, 0x08}, // +
		    {0x00, 0x50, 0x30, 0x00, 0x00}, // ,
		    {0x08, 0x08, 0x08, 0x08, 0x08}, // -
		    {0x00, 0x60, 0x60, 0x00, 0x00}, // .
		    {0x20, 0x10, 0x08, 0x04, 0x02}, // /
		    {0x3E, 0x51, 0x49, 0x45, 0x3E}, // 0
		    {0x00, 0x42, 0x7F, 0x40, 0x00}, // 1
		    {0x42, 0x61, 0x51, 0x49, 0x46}, // 2
		    {0x21, 0x41, 0x45, 0x4B, 0x31}, // 3
		    {0x18, 0x14, 0x12, 0x7F, 0x10}, // 4
		    {0x27, 0x45, 0x45, 0x45, 0x39}, // 5
		    {0x3C, 0x4A, 0x49, 0x49, 0x30}, // 6
		    {0x01, 0x71, 0x09, 0x05, 0x03}, // 7
		    {0x36, 0x49, 0x49, 0x49, 0x36}, // 8
		    {0x06, 0x49, 0x49, 0x29, 0x1E}, // 9
		    {0x00, 0x36, 0x36, 0x00, 0x00}, // :
		    {0x00, 0x56, 0x36, 0x00, 0x00}, // ;
		    {0x08, 0x14, 0x22, 0x41, 0x00}, // <
		    {0x14, 0x14, 0x14, 0x14, 0x14}, // =
		    {0x00, 0x41, 0x22, 0x14, 0x08}, // >
		    {0x02, 0x01, 0x51, 0x09, 0x06}, // ?
		    {0x32, 0x49, 0x79, 0x41, 0x3E}, // @
		    {0x7E, 0x11, 0x11, 0x11, 0x7E}, // A
		    {0x7F, 0x49, 0x49, 0x49, 0x36}, // B
		    {0x3E, 0x41, 0x41, 0x41, 0x22}, // C
		    {0x7F, 0x41, 0x41, 0x22, 0x1C}, // D
		    {0x7F, 0x49, 0x49, 0x49, 0x41}, // E
		    {0x7F, 0x09, 0x09, 0x09, 0x01}, // F
		    {0x3E, 0x41, 0x49, 0x49, 0x7A}, // G
		    {0x7F, 0x08, 0x08, 0x08, 0x7F}, // H
		    {0x00, 0x41, 0x7F, 0x41, 0x00}, // I
		    {0x20, 0x40, 0x41, 0x3F, 0x01}, // J
		    {0x7F, 0x08, 0x14, 0x22, 0x41}, // K
		    {0x7F, 0x40, 0x40, 0x40, 0x40}, // L
		    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, // M
		    {0x7F, 0x04, 0x08, 0x10, 0x7F}, // N
		    {0x3E, 0x41, 0x41, 0x41, 0x3E}, // O
		    {0x7F, 0x09, 0x09, 0x09, 0x06}, // P
		    {0x3E, 0x41, 0x51, 0x21, 0x5E}, // Q
		    {0x7F, 0x09, 0x19, 0x29, 0x46}, // R
		    {0x46, 0x49, 0x49, 0x49, 0x31}, // S
		    {0x01, 0x01, 0x7F, 0x01, 0x01}, // T
		    {0x3F, 0x40, 0x40, 0x40, 0x3F}, // U
		    {0x1F, 0x20, 0x40, 0x20, 0x1F}, // V
		    {0x3F, 0x40, 0x38, 0x40, 0x3F}, // W
		    {0x63, 0x14, 0x08, 0x14, 0x63}, // X
		    {0x07, 0x08, 0x70, 0x08, 0x07}, // Y
		    {0x61, 0x51, 0x49, 0x45, 0x43}, // Z
		    {0x00, 0x7F, 0x41, 0x41, 0x00}, // [
		    {0x02, 0x04, 0x08, 0x10, 0x20}, // backslash
		    {0x00, 0x41, 0x41, 0x7F, 0x00}, // ]
		    {0x04, 0x02, 0x01, 0x02, 0x04}, // ^
		    {0x40, 0x40, 0x40, 0x40, 0x40}, // _
		    {0x00, 0x01, 0x02, 0x04, 0x00}, // `
		    {0x20, 0x54, 0x54, 0x54, 0x78}, // a
		    {0x7F, 0x48, 0x44, 0x44, 0x38}, // b
		    {0x38, 0x44, 0x44, 0x44, 0x20}, // c
		    {0x38, 0x44, 0x44, 0x48, 0x7F}, // d
		    {0x38, 0x54, 0x54, 0x54, 0x18}, // e
		    {0x08, 0x7E, 0x09, 0x01, 0x02}, // f
		    {0x00, 0x00, 0x00, 0x00, 0x00}, // g (drawn from kDescenders)
		    {0x7F, 0x08, 0x04, 0x04, 0x78}, // h
		    {0x00, 0x44, 0x7D, 0x40, 0x00}, // i
		    {0x00, 0x00, 0x00, 0x00, 0x00}, // j (drawn from kDescenders)
		    {0x7F, 0x10, 0x28, 0x44, 0x00}, // k
		    {0x00, 0x41, 0x7F, 0x40, 0x00}, // l
		    {0x7C, 0x04, 0x18, 0x04, 0x78}, // m
		    {0x7C, 0x08, 0x04, 0x04, 0x78}, // n
		    {0x38, 0x44, 0x44, 0x44, 0x38}, // o
		    {0x00, 0x00, 0x00, 0x00, 0x00}, // p (drawn from kDescenders)
		    {0x00, 0x00, 0x00, 0x00, 0x00}, // q (drawn from kDescenders)
		    {0x7C, 0x08, 0x04, 0x04, 0x08}, // r
		    {0x48, 0x54, 0x54, 0x54, 0x20}, // s
		    {0x04, 0x3F, 0x44, 0x40, 0x20}, // t
		    {0x3C, 0x40, 0x40, 0x20, 0x7C}, // u
		    {0x1C, 0x20, 0x40, 0x20, 0x1C}, // v
		    {0x3C, 0x40, 0x30, 0x40, 0x3C}, // w
		    {0x44, 0x28, 0x10, 0x28, 0x44}, // x
		    {0x00, 0x00, 0x00, 0x00, 0x00}, // y (drawn from kDescenders)
		    {0x44, 0x64, 0x54, 0x4C, 0x44}, // z
		    {0x00, 0x08, 0x36, 0x41, 0x00}, // {
		    {0x00, 0x00, 0x7F, 0x00, 0x00}, // |
		    {0x00, 0x41, 0x36, 0x08, 0x00}, // }
		    {0x08, 0x08, 0x2A, 0x1C, 0x08}, // ~
		}};

		// The letters that hang below the line, nine rows each (the seven of the face, then two more).
		struct Descender
		{
			char character;
			std::array<std::string_view, kStockGlyphHeight> rows;
		};
		constexpr std::array<Descender, 5> kDescenders{{
		    {'g', {".....", ".....", ".XXXX", "X...X", "X...X", "X...X", ".XXXX", "....X", ".XXX."}},
		    {'j', {"..X..", ".....", ".XX..", "..X..", "..X..", "..X..", "..X..", "..X..", "XX..."}},
		    {'p', {".....", ".....", "XXXX.", "X...X", "X...X", "X...X", "XXXX.", "X....", "X...."}},
		    {'q', {".....", ".....", ".XXXX", "X...X", "X...X", "X...X", ".XXXX", "....X", "....X"}},
		    {'y', {".....", ".....", "X...X", "X...X", "X...X", "X...X", ".XXXX", "....X", ".XXX."}},
		}};

		using Rows = std::array<std::string, kStockGlyphHeight>;

		Rows BlankRows()
		{
			return Rows{".....", ".....", ".....", ".....", ".....", ".....", ".....", ".....", "....."};
		}

		// The nine rows of an ASCII character: 'X' for ink, '.' for none.
		Rows AsciiRows(char character)
		{
			Rows rows = BlankRows();
			for (const Descender& descender : kDescenders)
			{
				if (descender.character != character) continue;
				for (std::size_t row = 0; row < rows.size(); ++row)
					rows[row] = std::string(descender.rows[row]);
				return rows;
			}
			const auto& columns = kColumns[static_cast<std::size_t>(character - kFirst)];
			for (std::size_t column = 0; column < 5; ++column)
				for (std::size_t row = 0; row < 7; ++row)
					if (((static_cast<unsigned>(columns[column]) >> row) & 1U) != 0) rows[row][column] = 'X';
			return rows;
		}

		// A glyph drawn by hand, nine rows like the descenders above.
		struct Drawn
		{
			char32_t codePoint;
			Rows rows;
		};
		// clang-format off
		const std::vector<Drawn>& DrawnGlyphs()
		{
			static const std::vector<Drawn> glyphs{
			    {0xA1, {"..X..", ".....", "..X..", "..X..", "..X..", "..X..", "..X..", ".....", "....."}}, // ¡
			    {0xA2, {".....", "..X..", ".XXX.", "X.X..", "X.X..", ".XXX.", "..X..", ".....", "....."}}, // ¢
			    {0xA3, {"..XX.", ".X..X", ".X...", "XXX..", ".X...", ".X...", "XXXXX", ".....", "....."}}, // £
			    {0xA5, {"X...X", ".X.X.", "XXXXX", "..X..", "XXXXX", "..X..", "..X..", ".....", "....."}}, // ¥
			    {0xA7, {".XXXX", "X....", ".XXX.", "X...X", ".XXX.", "....X", "XXXX.", ".....", "....."}}, // §
			    {0xA8, {".X.X.", ".....", ".....", ".....", ".....", ".....", ".....", ".....", "....."}}, // ¨
			    {0xAA, {".XX..", "X.X..", ".XX..", ".....", "XXX..", ".....", ".....", ".....", "....."}}, // ª
			    {0xAB, {".....", ".....", "..X.X", ".X.X.", "X.X..", ".X.X.", "..X.X", ".....", "....."}}, // «
			    {0xB0, {".XX..", "X..X.", "X..X.", ".XX..", ".....", ".....", ".....", ".....", "....."}}, // °
			    {0xB1, {".....", "..X..", "..X..", "XXXXX", "..X..", ".....", "XXXXX", ".....", "....."}}, // ±
			    {0xB2, {".XX..", "X..X.", "..X..", ".X...", "XXXX.", ".....", ".....", ".....", "....."}}, // ²
			    {0xB3, {"XXX..", "..X..", ".XX..", "..X..", "XXX..", ".....", ".....", ".....", "....."}}, // ³
			    {0xB4, {"...X.", "..X..", ".....", ".....", ".....", ".....", ".....", ".....", "....."}}, // ´
			    {0xB5, {".....", ".....", "X...X", "X...X", "X...X", "X..XX", "XXX.X", "X....", "X...."}}, // µ
			    {0xB6, {".XXXX", "XXX.X", "XXX.X", ".XX.X", "..X.X", "..X.X", "..X.X", ".....", "....."}}, // ¶
			    {0xB7, {".....", ".....", ".....", "..X..", ".....", ".....", ".....", ".....", "....."}}, // ·
			    {0xB8, {".....", ".....", ".....", ".....", ".....", ".....", ".....", "..X..", ".XX.."}}, // ¸
			    {0xB9, {".X...", "XX...", ".X...", ".X...", "XXX..", ".....", ".....", ".....", "....."}}, // ¹
			    {0xBA, {".X...", "X.X..", "X.X..", ".X...", ".....", "XXX..", ".....", ".....", "....."}}, // º
			    {0xBB, {".....", ".....", "X.X..", ".X.X.", "..X.X", ".X.X.", "X.X..", ".....", "....."}}, // »
			    {0xBF, {"..X..", ".....", "..X..", ".X...", "X....", "X...X", ".XXX.", ".....", "....."}}, // ¿
			    {0xC6, {".XXXX", "X.X..", "X.X..", "XXXX.", "X.X..", "X.X..", "X.XXX", ".....", "....."}}, // Æ
			    {0xD0, {"XXXX.", ".X..X", ".X..X", "XXX.X", ".X..X", ".X..X", "XXXX.", ".....", "....."}}, // Ð
			    {0xD7, {".....", "X...X", ".X.X.", "..X..", ".X.X.", "X...X", ".....", ".....", "....."}}, // ×
			    {0xD8, {".XXX.", "X..XX", "X.X.X", "X.X.X", "X.X.X", "XX..X", ".XXX.", ".....", "....."}}, // Ø
			    {0xDE, {"X....", "XXXX.", "X...X", "X...X", "XXXX.", "X....", "X....", ".....", "....."}}, // Þ
			    {0xDF, {".XXX.", "X...X", "X..X.", "X.XX.", "X...X", "X...X", "X.XX.", ".....", "....."}}, // ß
			    {0xE6, {".....", ".....", "XXXX.", "..X.X", "XXXXX", "X.X..", "XXXXX", ".....", "....."}}, // æ
			    {0xF0, {"..X.X", "...X.", ".XXX.", "X...X", "X...X", "X...X", ".XXX.", ".....", "....."}}, // ð
			    {0xF7, {".....", "..X..", ".....", "XXXXX", ".....", "..X..", ".....", ".....", "....."}}, // ÷
			    {0xF8, {".....", ".....", ".XXX.", "X..XX", "X.X.X", "XX..X", ".XXX.", ".....", "....."}}, // ø
			    {0xFE, {"X....", "X....", "XXXX.", "X...X", "X...X", "X...X", "XXXX.", "X....", "X...."}}, // þ
			    {0x152, {".XXXX", "X.X..", "X.X..", "X.XX.", "X.X..", "X.X..", ".XXXX", ".....", "....."}}, // Œ
			    {0x153, {".....", ".....", ".XXXX", "X.X..", "X.XXX", "X.X..", ".XXXX", ".....", "....."}}, // œ
			    {0x2013, {".....", ".....", ".....", ".....", "XXXXX", ".....", ".....", ".....", "....."}}, // en dash
			    {0x2014, {".....", ".....", ".....", "XXXXX", "XXXXX", ".....", ".....", ".....", "....."}}, // em dash
			    {0x2018, {"..X..", ".XX..", ".XX..", ".....", ".....", ".....", ".....", ".....", "....."}}, // left single quote
			    {0x2019, {"..XX.", "..XX.", "..X..", ".....", ".....", ".....", ".....", ".....", "....."}}, // right single quote
			    {0x201A, {".....", ".....", ".....", ".....", ".....", "..XX.", "..XX.", "..X..", "....."}}, // low single quote
			    {0x201C, {".X..X", "XX.XX", "XX.XX", ".....", ".....", ".....", ".....", ".....", "....."}}, // left double quote
			    {0x201D, {"XX.XX", "XX.XX", "X..X.", ".....", ".....", ".....", ".....", ".....", "....."}}, // right double quote
			    {0x201E, {".....", ".....", ".....", ".....", ".....", "XX.XX", "XX.XX", "X..X.", "....."}}, // low double quote
			    {0x2022, {".....", ".....", ".XXX.", ".XXX.", ".XXX.", ".....", ".....", ".....", "....."}}, // bullet
			    {0x2026, {".....", ".....", ".....", ".....", ".....", ".....", "X.X.X", ".....", "....."}}, // ellipsis
			    {0x20AC, {"..XXX", ".X...", "XXXX.", ".X...", "XXXX.", ".X...", "..XXX", ".....", "....."}}, // euro
			};
			return glyphs;
		}
		// clang-format on

		enum class Accent
		{
			Grave,
			Acute,
			Circumflex,
			Tilde,
			Diaeresis,
			Ring,
			Cedilla
		};

		// A capital with an accent: Latin-1 U+00C0 to U+00DD, and the lower-case form 0x20 above it.
		struct Accented
		{
			char32_t capital;
			char base; // the capital's ASCII letter
			Accent accent;
		};
		constexpr std::array<Accented, 26> kAccented{{
		    {0xC0, 'A', Accent::Grave},      {0xC1, 'A', Accent::Acute},      {0xC2, 'A', Accent::Circumflex},
		    {0xC3, 'A', Accent::Tilde},      {0xC4, 'A', Accent::Diaeresis},  {0xC5, 'A', Accent::Ring},
		    {0xC7, 'C', Accent::Cedilla},    {0xC8, 'E', Accent::Grave},      {0xC9, 'E', Accent::Acute},
		    {0xCA, 'E', Accent::Circumflex}, {0xCB, 'E', Accent::Diaeresis},  {0xCC, 'I', Accent::Grave},
		    {0xCD, 'I', Accent::Acute},      {0xCE, 'I', Accent::Circumflex}, {0xCF, 'I', Accent::Diaeresis},
		    {0xD1, 'N', Accent::Tilde},      {0xD2, 'O', Accent::Grave},      {0xD3, 'O', Accent::Acute},
		    {0xD4, 'O', Accent::Circumflex}, {0xD5, 'O', Accent::Tilde},      {0xD6, 'O', Accent::Diaeresis},
		    {0xD9, 'U', Accent::Grave},      {0xDA, 'U', Accent::Acute},      {0xDB, 'U', Accent::Circumflex},
		    {0xDC, 'U', Accent::Diaeresis},  {0xDD, 'Y', Accent::Acute},
		}};

		// The row to drop so a capital fits in six rows under a one-row accent. Letters not listed keep seven.
		int SquashRow(char capital)
		{
			switch (capital)
			{
			case 'A':
			case 'E':
			case 'I':
			case 'O':
			case 'U':
				return 2;
			case 'N':
				return 1;
			case 'Y':
				return 5;
			default:
				return 3;
			}
		}

		// The accent as two rows above a lower-case letter (rows 0 and 1) ...
		std::array<std::string_view, 2> SmallAccent(Accent accent)
		{
			switch (accent)
			{
			case Accent::Grave:
				return {".X...", "..X.."};
			case Accent::Acute:
				return {"...X.", "..X.."};
			case Accent::Circumflex:
				return {"..X..", ".X.X."};
			case Accent::Tilde:
				return {".....", "X.XX."};
			case Accent::Diaeresis:
				return {".....", ".X.X."};
			case Accent::Ring:
				return {".XXX.", ".X.X."};
			case Accent::Cedilla:
				break;
			}
			return {".....", "....."};
		}

		// ... and as one row above a capital that has been squashed to six rows.
		std::string_view CapitalAccent(Accent accent)
		{
			switch (accent)
			{
			case Accent::Grave:
				return ".X...";
			case Accent::Acute:
				return "...X.";
			case Accent::Circumflex:
				return "..X..";
			case Accent::Tilde:
				return "X.XX.";
			case Accent::Diaeresis:
				return ".X.X.";
			case Accent::Ring:
				return ".XXX.";
			case Accent::Cedilla:
				break;
			}
			return ".....";
		}

		void AddCedilla(Rows& rows)
		{
			rows[7] = "..X..";
			rows[8] = ".XX..";
		}

		Rows AccentedRows(char base, Accent accent)
		{
			Rows rows = AsciiRows(base);
			const bool capital = base >= 'A' && base <= 'Z';
			if (accent == Accent::Cedilla)
			{
				AddCedilla(rows);
				return rows;
			}
			if (capital)
			{
				// Drop one row so the capital sits in rows 1 to 6, keeping its baseline, and put the accent in row 0.
				const auto drop = static_cast<std::size_t>(SquashRow(base));
				Rows squashed = BlankRows();
				std::size_t out = 1;
				for (std::size_t row = 0; row < 7; ++row)
					if (row != drop) squashed[out++] = rows[row];
				squashed[0] = std::string(CapitalAccent(accent));
				return squashed;
			}
			if (base == 'i') rows[0] = rows[1] = ".....";
			const auto marks = SmallAccent(accent);
			rows[0] = std::string(marks[0]);
			rows[1] = std::string(marks[1]);
			return rows;
		}

		Image RowsToImage(const Rows& rows)
		{
			Image image(kStockGlyphWidth, kStockGlyphHeight);
			constexpr Rgba white{255, 255, 255, 255};
			for (std::size_t row = 0; row < rows.size(); ++row)
				for (std::size_t column = 0; column < 5; ++column)
					if (rows[row][column] == 'X') image.Set(static_cast<int>(column), static_cast<int>(row), white);
			return image;
		}

		void AddSprite(PixelSheet& sheet, char32_t codePoint, const Rows& rows)
		{
			SheetSprite sprite;
			core::AppendUtf8(sprite.name, codePoint);
			sprite.frameWidth = kStockGlyphWidth;
			sprite.frameHeight = kStockGlyphHeight;
			sprite.frames = 1;
			sprite.image = RowsToImage(rows);
			sheet.sprites.push_back(std::move(sprite));
		}
	} // namespace

	PixelSheet StockFontSheet()
	{
		PixelSheet sheet;
		for (char character = kFirst; character <= kLast; ++character)
			AddSprite(sheet, static_cast<char32_t>(character), AsciiRows(character));
		for (const Accented& entry : kAccented)
		{
			AddSprite(sheet, entry.capital, AccentedRows(entry.base, entry.accent));
			const char small = static_cast<char>(entry.base + ('a' - 'A'));
			AddSprite(sheet, entry.capital + 0x20, AccentedRows(small, entry.accent));
		}
		AddSprite(sheet, 0x178, AccentedRows('Y', Accent::Diaeresis)); // Ÿ
		AddSprite(sheet, 0xFF, AccentedRows('y', Accent::Diaeresis));  // ÿ
		for (const Drawn& glyph : DrawnGlyphs())
			AddSprite(sheet, glyph.codePoint, glyph.rows);
		return sheet;
	}

	StockFont MakeStockFont()
	{
		const PixelSheet sheet = StockFontSheet();
		std::vector<const Image*> images;
		for (const SheetSprite& sprite : sheet.sprites)
			images.push_back(&sprite.image);
		StockFont stock;
		stock.atlas = PackAtlas(images);
		stock.font.advance = kStockFontAdvance;
		stock.font.lineHeight = kStockFontLineHeight;
		for (std::size_t i = 0; i < sheet.sprites.size(); ++i)
			if (const std::optional<char32_t> codePoint = GlyphNameCodePoint(sheet.sprites[i].name))
				stock.font.SetGlyph(*codePoint, stock.atlas.regions[i]);
		return stock;
	}
} // namespace engine::graphics
