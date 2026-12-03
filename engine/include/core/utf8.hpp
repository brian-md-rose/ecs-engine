#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace engine::core
{
	// What invalid UTF-8 decodes to: U+FFFD, the replacement character.
	inline constexpr char32_t kReplacementCharacter = 0xFFFD;

	// One decoded character: its code point and how many bytes of the text it used (at least 1).
	struct DecodedCharacter
	{
		char32_t codePoint = 0;
		std::size_t length = 1;
	};

	// Decodes the character at the start of text, which must not be empty. Anything that is not valid
	// UTF-8 (a stray continuation byte, a truncated or overlong sequence, a surrogate, a value above
	// U+10FFFF) decodes to kReplacementCharacter and uses one byte, so decoding always moves on and a
	// bad byte costs one replacement, not the rest of the text.
	[[nodiscard]] DecodedCharacter DecodeUtf8(std::string_view text) noexcept;

	// How many characters (code points, with each invalid byte counting as one) text holds.
	[[nodiscard]] std::size_t CountCodePoints(std::string_view text) noexcept;

	// How many bytes the first count characters of text take (all of it if it has fewer).
	[[nodiscard]] std::size_t ByteLengthOfCodePoints(std::string_view text, std::size_t count) noexcept;

	// Appends codePoint to out as UTF-8. A surrogate or a value above U+10FFFF is written as U+FFFD.
	void AppendUtf8(std::string& out, char32_t codePoint);

	// Reads "U+0416" or "u+416" (1 to 6 hex digits) as a code point; nullopt for anything else.
	[[nodiscard]] std::optional<char32_t> ParseCodePointName(std::string_view name) noexcept;
} // namespace engine::core
