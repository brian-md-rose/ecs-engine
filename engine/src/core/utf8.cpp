#include "core/utf8.hpp"

#include <cstdint>

namespace engine::core
{
	namespace
	{
		[[nodiscard]] bool IsContinuation(char byte) noexcept
		{
			return (static_cast<unsigned char>(byte) & 0xC0U) == 0x80U;
		}
	} // namespace

	DecodedCharacter DecodeUtf8(std::string_view text) noexcept
	{
		const DecodedCharacter bad{.codePoint = kReplacementCharacter, .length = 1};
		if (text.empty()) return bad;
		const auto lead = static_cast<unsigned char>(text[0]);
		if (lead < 0x80U) return {.codePoint = lead, .length = 1};

		std::size_t length = 0;
		char32_t code = 0;
		char32_t minimum = 0;
		if ((lead & 0xE0U) == 0xC0U)
		{
			length = 2;
			code = lead & 0x1FU;
			minimum = 0x80;
		}
		else if ((lead & 0xF0U) == 0xE0U)
		{
			length = 3;
			code = lead & 0x0FU;
			minimum = 0x800;
		}
		else if ((lead & 0xF8U) == 0xF0U)
		{
			length = 4;
			code = lead & 0x07U;
			minimum = 0x10000;
		}
		else
		{
			return bad;
		}

		if (text.size() < length) return bad;
		for (std::size_t i = 1; i < length; ++i)
		{
			if (!IsContinuation(text[i])) return bad;
			code = (code << 6U) | (static_cast<unsigned char>(text[i]) & 0x3FU);
		}
		const bool surrogate = code >= 0xD800 && code <= 0xDFFF;
		if (code < minimum || surrogate || code > 0x10FFFF) return bad;
		return {.codePoint = code, .length = length};
	}

	std::size_t CountCodePoints(std::string_view text) noexcept
	{
		std::size_t count = 0;
		while (!text.empty())
		{
			text.remove_prefix(DecodeUtf8(text).length);
			++count;
		}
		return count;
	}

	std::size_t ByteLengthOfCodePoints(std::string_view text, std::size_t count) noexcept
	{
		std::size_t bytes = 0;
		while (count > 0 && bytes < text.size())
		{
			bytes += DecodeUtf8(text.substr(bytes)).length;
			--count;
		}
		return bytes;
	}

	void AppendUtf8(std::string& out, char32_t codePoint)
	{
		if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) codePoint = kReplacementCharacter;
		const auto push = [&out](std::uint32_t value)
		{
			out.push_back(static_cast<char>(value));
		};
		const auto code = static_cast<std::uint32_t>(codePoint);
		if (code < 0x80U)
		{
			push(code);
		}
		else if (code < 0x800U)
		{
			push(0xC0U | (code >> 6U));
			push(0x80U | (code & 0x3FU));
		}
		else if (code < 0x10000U)
		{
			push(0xE0U | (code >> 12U));
			push(0x80U | ((code >> 6U) & 0x3FU));
			push(0x80U | (code & 0x3FU));
		}
		else
		{
			push(0xF0U | (code >> 18U));
			push(0x80U | ((code >> 12U) & 0x3FU));
			push(0x80U | ((code >> 6U) & 0x3FU));
			push(0x80U | (code & 0x3FU));
		}
	}

	std::optional<char32_t> ParseCodePointName(std::string_view name) noexcept
	{
		if (name.size() < 3 || name.size() > 8 || (name[0] != 'U' && name[0] != 'u') || name[1] != '+')
			return std::nullopt;
		std::uint32_t value = 0;
		for (const char digit : name.substr(2))
		{
			std::uint32_t d = 0;
			if (digit >= '0' && digit <= '9')
				d = static_cast<std::uint32_t>(digit - '0');
			else if (digit >= 'a' && digit <= 'f')
				d = static_cast<std::uint32_t>(digit - 'a') + 10U;
			else if (digit >= 'A' && digit <= 'F')
				d = static_cast<std::uint32_t>(digit - 'A') + 10U;
			else
				return std::nullopt;
			value = value * 16U + d;
		}
		if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return std::nullopt;
		return static_cast<char32_t>(value);
	}
} // namespace engine::core
