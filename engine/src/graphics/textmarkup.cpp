#include "graphics/textmarkup.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

#include "core/utf8.hpp"

namespace engine::graphics
{
	namespace
	{
		[[nodiscard]] std::optional<Color> ParseHexColor(std::string_view digits) noexcept
		{
			if (digits.size() != 6) return std::nullopt;
			std::uint32_t value = 0;
			const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
			if (error != std::errc{} || end != digits.data() + digits.size()) return std::nullopt;
			return Color{static_cast<std::uint8_t>(value >> 16U), static_cast<std::uint8_t>(value >> 8U),
			             static_cast<std::uint8_t>(value)};
		}

		// A longer pause is cut to this, which also keeps the hundredths written by ToMarkupSource in range.
		constexpr float kMaxPauseSeconds = 3600.0f;

		[[nodiscard]] std::optional<float> ParseSeconds(std::string_view text) noexcept
		{
			if (text.empty() || text.size() > 8) return std::nullopt;
			// Digits with at most one point: from_chars for floating point is not available everywhere.
			float whole = 0;
			float scale = 0;
			for (const char c : text)
			{
				if (c == '.')
				{
					if (scale != 0) return std::nullopt;
					scale = 1;
				}
				else if (c >= '0' && c <= '9')
				{
					const auto digit = static_cast<float>(c - '0');
					if (scale == 0)
					{
						whole = whole * 10.0f + digit;
					}
					else
					{
						scale /= 10.0f;
						whole += digit * scale;
					}
				}
				else
				{
					return std::nullopt;
				}
			}
			if (text == ".") return std::nullopt;
			return std::min(whole, kMaxPauseSeconds);
		}

		[[nodiscard]] std::string HexColor(Color color)
		{
			constexpr std::string_view digits = "0123456789ABCDEF";
			std::string out;
			for (const std::uint8_t channel : {color.r, color.g, color.b})
			{
				out.push_back(digits[static_cast<std::size_t>(channel >> 4U)]);
				out.push_back(digits[static_cast<std::size_t>(channel & 0xFU)]);
			}
			return out;
		}
	} // namespace

	MarkupText ParseMarkup(std::string_view source)
	{
		MarkupText markup;
		std::optional<std::size_t> openColor;
		Color currentColor{};
		const auto closeColor = [&]
		{
			if (!openColor) return;
			if (markup.text.size() > *openColor)
				markup.colors.push_back({.begin = *openColor, .end = markup.text.size(), .color = currentColor});
			openColor.reset();
		};

		std::size_t i = 0;
		while (i < source.size())
		{
			if (source[i] != '{')
			{
				markup.text.push_back(source[i++]);
				continue;
			}
			if (source.substr(i, 2) == "{{")
			{
				markup.text.push_back('{');
				i += 2;
				continue;
			}
			const std::size_t close = source.find('}', i);
			const std::string_view tag =
			    close == std::string_view::npos ? std::string_view{} : source.substr(i + 1, close - i - 1);
			bool understood = false;
			if (tag.starts_with("c:"))
			{
				if (const std::optional<Color> color = ParseHexColor(tag.substr(2)))
				{
					closeColor();
					openColor = markup.text.size();
					currentColor = *color;
					understood = true;
				}
			}
			else if (tag == "/c")
			{
				closeColor();
				understood = true;
			}
			else if (tag.starts_with("p:"))
			{
				if (const std::optional<float> seconds = ParseSeconds(tag.substr(2)))
				{
					markup.pauses.push_back({.offset = markup.text.size(),
				                         .seconds = *seconds,
				                         .pageBreaksBefore = markup.pageBreaks.size()});
					understood = true;
				}
			}
			else if (tag == "pg")
			{
				markup.pageBreaks.push_back(markup.text.size());
				understood = true;
			}

			if (understood)
			{
				i = close + 1;
			}
			else
			{
				markup.text.push_back(source[i++]); // a lone { stays as written
			}
		}
		closeColor();
		return markup;
	}

	Color ColorAt(const MarkupText& markup, std::size_t offset, Color fallback) noexcept
	{
		for (const ColorSpan& span : markup.colors)
		{
			if (offset >= span.begin && offset < span.end)
				return Color{span.color.r, span.color.g, span.color.b, fallback.a}; // a tag sets RGB only
		}
		return fallback;
	}

	MarkupText SliceMarkup(const MarkupText& markup, std::size_t begin, std::size_t end)
	{
		end = std::min(end, markup.text.size());
		begin = std::min(begin, end);
		MarkupText slice;
		slice.text = markup.text.substr(begin, end - begin);
		for (const ColorSpan& span : markup.colors)
		{
			const std::size_t from = std::max(span.begin, begin);
			const std::size_t to = std::min(span.end, end);
			if (from < to) slice.colors.push_back({.begin = from - begin, .end = to - begin, .color = span.color});
		}
		for (const TextPause& pause : markup.pauses)
		{
			if (pause.offset >= begin && pause.offset < end)
				slice.pauses.push_back({.offset = pause.offset - begin, .seconds = pause.seconds});
		}
		return slice;
	}

	std::string ToMarkupSource(const MarkupText& markup)
	{
		std::string out;
		std::size_t colorIndex = 0;
		std::size_t pauseIndex = 0;
		std::size_t pageIndex = 0;
		bool open = false;
		for (std::size_t at = 0; at <= markup.text.size(); ++at)
		{
			if (open && colorIndex > 0 && markup.colors[colorIndex - 1].end == at)
			{
				out += "{/c}";
				open = false;
			}
			while (pageIndex < markup.pageBreaks.size() && markup.pageBreaks[pageIndex] == at)
			{
				out += "{pg}";
				++pageIndex;
			}
			while (pauseIndex < markup.pauses.size() && markup.pauses[pauseIndex].offset == at)
			{
				// Written with two decimals; pauses are typed by a person, so this keeps the usual ones exact.
				const auto hundredths = static_cast<int>(std::lround(markup.pauses[pauseIndex].seconds * 100.0f));
				out += "{p:" + std::to_string(hundredths / 100) + "." + (hundredths % 100 < 10 ? "0" : "") +
				       std::to_string(hundredths % 100) + "}";
				++pauseIndex;
			}
			if (colorIndex < markup.colors.size() && markup.colors[colorIndex].begin == at)
			{
				out += "{c:" + HexColor(markup.colors[colorIndex].color) + "}";
				open = true;
				++colorIndex;
			}
			if (at < markup.text.size())
			{
				if (markup.text[at] == '{') out.push_back('{');
				out.push_back(markup.text[at]);
			}
		}
		if (open) out += "{/c}";
		return out;
	}

	void LayoutMarkupText(const BitmapFont& font, const MarkupText& markup, Position origin, int scale, int wrapWidth,
	                      Align align, Color fallback, std::size_t visibleBytes, std::vector<ColoredGlyphQuad>& quads)
	{
		const auto advance = static_cast<float>(font.advance * scale);
		const auto lineHeight = static_cast<float>(font.lineHeight * scale);
		float top = origin.y;
		for (const std::string_view line : WrapText(font, markup.text, wrapWidth, scale))
		{
			const auto lineStart = static_cast<std::size_t>(line.data() - markup.text.data());
			float x = align == Align::Left
			              ? origin.x
			              : AlignedX(origin.x, align,
			                         static_cast<int>(core::CountCodePoints(line)) * font.advance * scale);
			std::size_t used = 0;
			while (used < line.size())
			{
				const core::DecodedCharacter character = core::DecodeUtf8(line.substr(used));
				if (lineStart + used < visibleBytes)
				{
					if (const PixelRect* glyph = font.GlyphOrPlaceholder(character.codePoint))
					{
						quads.push_back({.quad = {.screen = {x, top}, .source = *glyph},
						                 .color = ColorAt(markup, lineStart + used, fallback)});
					}
				}
				used += character.length;
				x += advance;
			}
			top += lineHeight;
		}
	}
} // namespace engine::graphics
