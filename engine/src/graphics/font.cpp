#include "graphics/font.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "core/utf8.hpp"

namespace engine::graphics
{
	namespace
	{
		// Calls emit(line) for each line of text wrapped to maxWidth, without allocating. See WrapText.
		template <typename Emit>
		void ForEachLine(const BitmapFont& font, std::string_view text, int maxWidth, int scale, Emit&& emit)
		{
			if (text.empty()) return;

			const int cell = std::max(font.advance * scale, 1);
			const bool wrapping = maxWidth > 0;
			const std::size_t maxChars = wrapping ? static_cast<std::size_t>(std::max(maxWidth / cell, 1))
			                                      : std::numeric_limits<std::size_t>::max();
			// Wrapped lines lose their trailing spaces, so alignment sees only the visible text; with no
			// width the text is left exactly as written.
			const auto emitLine = [&](std::string_view line)
			{
				if (wrapping)
				{
					while (!line.empty() && line.back() == ' ')
						line.remove_suffix(1);
				}
				emit(line);
			};

			std::size_t paragraphStart = 0;
			while (paragraphStart <= text.size())
			{
				std::size_t paragraphEnd = text.find('\n', paragraphStart);
				if (paragraphEnd == std::string_view::npos) paragraphEnd = text.size();
				const std::string_view paragraph = text.substr(paragraphStart, paragraphEnd - paragraphStart);
				paragraphStart = paragraphEnd + 1;

				// The line being built is paragraph[lineStart, lineEnd), words joined by single spaces
				// exactly as in the source, so every line is a piece of the text.
				std::size_t lineStart = 0;
				std::size_t lineEnd = 0;
				bool open = false;

				std::size_t pos = 0;
				while (pos <= paragraph.size())
				{
					std::size_t wordEnd = paragraph.find(' ', pos);
					if (wordEnd == std::string_view::npos) wordEnd = paragraph.size();
					const std::size_t length = core::CountCodePoints(paragraph.substr(pos, wordEnd - pos));
					const std::size_t needed =
					    open ? core::CountCodePoints(paragraph.substr(lineStart, wordEnd - lineStart)) : length;
					if (needed <= maxChars)
					{
						if (!open)
						{
							lineStart = pos;
							open = true;
						}
						lineEnd = wordEnd;
					}
					else if (length > 0)
					{
						if (open) emitLine(paragraph.substr(lineStart, lineEnd - lineStart));
						std::size_t at = pos;
						while (core::CountCodePoints(paragraph.substr(at, wordEnd - at)) > maxChars)
						{
							const std::size_t bytes = core::ByteLengthOfCodePoints(paragraph.substr(at), maxChars);
							emit(paragraph.substr(at, bytes));
							at += bytes;
						}
						lineStart = at;
						lineEnd = wordEnd;
						open = true;
					}
					pos = wordEnd + 1;
				}
				if (open) emitLine(paragraph.substr(lineStart, lineEnd - lineStart));
			}
		}
	} // namespace

	void BitmapFont::SetGlyph(char32_t codePoint, PixelRect source)
	{
		glyphs.insert_or_assign(codePoint, source);
	}

	void BitmapFont::SetGlyph(char character, PixelRect source)
	{
		if (static_cast<unsigned char>(character) < 128) SetGlyph(static_cast<char32_t>(character), source);
	}

	const PixelRect* BitmapFont::Glyph(char32_t codePoint) const noexcept
	{
		const auto found = glyphs.find(codePoint);
		return found == glyphs.end() ? nullptr : &found->second;
	}

	const PixelRect* BitmapFont::Glyph(char character) const noexcept
	{
		if (static_cast<unsigned char>(character) >= 128) return nullptr;
		return Glyph(static_cast<char32_t>(character));
	}

	const PixelRect* BitmapFont::GlyphOrPlaceholder(char32_t codePoint) const noexcept
	{
		if (const PixelRect* glyph = Glyph(codePoint)) return glyph;
		// Spaces and control characters (and the no-break space) are gaps; anything else unknown is made visible.
		if (codePoint <= U' ' || (codePoint >= 0x7F && codePoint <= 0xA0)) return nullptr;
		if (placeholder) return &*placeholder;
		return Glyph(U'?');
	}

	const PixelRect* BitmapFont::GlyphOrPlaceholder(char character) const noexcept
	{
		if (static_cast<unsigned char>(character) >= 128) return GlyphOrPlaceholder(core::kReplacementCharacter);
		return GlyphOrPlaceholder(static_cast<char32_t>(character));
	}

	std::optional<char32_t> GlyphNameCodePoint(std::string_view name) noexcept
	{
		if (const std::optional<char32_t> code = core::ParseCodePointName(name)) return code;
		if (name.empty()) return std::nullopt;
		const core::DecodedCharacter character = core::DecodeUtf8(name);
		if (character.length != name.size() || character.codePoint == core::kReplacementCharacter) return std::nullopt;
		return character.codePoint;
	}

	void LayoutText(const BitmapFont& font, std::string_view text, Position origin, int scale,
	                std::vector<GlyphQuad>& quads)
	{
		LayoutText(font, text, origin, scale, 0, Align::Left, quads);
	}

	void LayoutText(const BitmapFont& font, std::string_view text, Position origin, int scale, int wrapWidth,
	                Align align, std::vector<GlyphQuad>& quads)
	{
		const auto advance = static_cast<float>(font.advance * scale);
		const auto lineHeight = static_cast<float>(font.lineHeight * scale);
		float top = origin.y;
		ForEachLine(font, text, wrapWidth, scale, [&](std::string_view line)
		{
			// Left keeps the origin as given, so a caller that snapped it keeps its position.
			const float left =
			    align == Align::Left
			        ? origin.x
			        : AlignedX(origin.x, align, static_cast<int>(core::CountCodePoints(line)) * font.advance * scale);
			float x = left;
			for (std::string_view rest = line; !rest.empty();)
			{
				const core::DecodedCharacter character = core::DecodeUtf8(rest);
				rest.remove_prefix(character.length);
				if (const PixelRect* glyph = font.GlyphOrPlaceholder(character.codePoint))
				{
					quads.push_back({.screen = {x, top}, .source = *glyph});
				}
				x += advance;
			}
			top += lineHeight;
		});
	}

	std::vector<std::string_view> WrapText(const BitmapFont& font, std::string_view text, int maxWidth, int scale)
	{
		std::vector<std::string_view> lines;
		ForEachLine(font, text, maxWidth, scale, [&lines](std::string_view line)
		{
			lines.push_back(line);
		});
		return lines;
	}

	TextSize MeasureText(const BitmapFont& font, std::string_view text, int maxWidth, int scale)
	{
		std::size_t widest = 0;
		int count = 0;
		ForEachLine(font, text, maxWidth, scale, [&](std::string_view line)
		{
			widest = std::max(widest, core::CountCodePoints(line));
			++count;
		});
		return {.width = static_cast<int>(widest) * font.advance * scale, .height = count * font.lineHeight * scale};
	}

	int TextWidth(const BitmapFont& font, std::string_view text, int scale)
	{
		std::size_t widest = 0;
		while (!text.empty())
		{
			const std::size_t end = std::min(text.find('\n'), text.size());
			widest = std::max(widest, core::CountCodePoints(text.substr(0, end)));
			text.remove_prefix(std::min(end + 1, text.size()));
		}
		return static_cast<int>(widest) * font.advance * scale;
	}

	int TextHeight(const BitmapFont& font, std::string_view text, int scale)
	{
		if (text.empty()) return 0;
		const auto lines = static_cast<int>(std::ranges::count(text, '\n')) + 1;
		return lines * font.lineHeight * scale;
	}

	float AlignedX(float anchorX, Align align, int width) noexcept
	{
		const auto pixels = static_cast<float>(width);
		switch (align)
		{
		case Align::Left:
			break;
		case Align::Centre:
			return std::floor(anchorX - pixels / 2.0f);
		case Align::Right:
			return std::floor(anchorX - pixels);
		}
		return std::floor(anchorX);
	}
} // namespace engine::graphics
