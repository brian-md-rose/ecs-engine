#include <catch2/catch_test_macros.hpp>

#include <string>

#include "core/utf8.hpp"

namespace
{
	using engine::core::DecodeUtf8;
	using engine::core::kReplacementCharacter;
} // namespace

TEST_CASE("DecodeUtf8 reads one to four byte characters", "[core][utf8]")
{
	CHECK(DecodeUtf8("A").codePoint == U'A');
	CHECK(DecodeUtf8("A").length == 1);
	CHECK(DecodeUtf8("\xC3\xA9").codePoint == 0xE9); // e acute
	CHECK(DecodeUtf8("\xC3\xA9").length == 2);
	CHECK(DecodeUtf8("\xCE\xA9").codePoint == 0x3A9); // Greek capital omega
	CHECK(DecodeUtf8("\xD0\x96").codePoint == 0x416); // Cyrillic Zhe
	CHECK(DecodeUtf8("\xE2\x82\xAC").codePoint == 0x20AC);
	CHECK(DecodeUtf8("\xE2\x82\xAC").length == 3);
	CHECK(DecodeUtf8("\xF0\x9F\x98\x80").codePoint == 0x1F600);
	CHECK(DecodeUtf8("\xF0\x9F\x98\x80").length == 4);
	CHECK(DecodeUtf8("\xC3\xA9xyz").length == 2); // only the first character
}

TEST_CASE("DecodeUtf8 turns every kind of invalid input into one replacement byte", "[core][utf8]")
{
	const char* const bad[] = {
	    "\x80",             // a continuation byte on its own
	    "\xC3",             // truncated
	    "\xC3\x28",         // the continuation is not one
	    "\xE2\x82",         // truncated three-byte
	    "\xC0\x80",         // overlong NUL
	    "\xE0\x80\x80",     // overlong
	    "\xED\xA0\x80",     // a surrogate (U+D800)
	    "\xF4\x90\x80\x80", // above U+10FFFF
	    "\xF8\x88\x80\x80\x80",
	    "\xFF",
	};
	for (const char* const text : bad)
	{
		INFO(text);
		const auto decoded = DecodeUtf8(text);
		CHECK(decoded.codePoint == kReplacementCharacter);
		CHECK(decoded.length == 1);
	}
	CHECK(DecodeUtf8("").codePoint == kReplacementCharacter);
}

TEST_CASE("CountCodePoints counts characters and counts each bad byte once", "[core][utf8]")
{
	CHECK(engine::core::CountCodePoints("") == 0);
	CHECK(engine::core::CountCodePoints("abc") == 3);
	CHECK(engine::core::CountCodePoints("a\xC3\xA9z") == 3);
	CHECK(engine::core::CountCodePoints("\xE2\x82\xAC\xF0\x9F\x98\x80") == 2);
	CHECK(engine::core::CountCodePoints("a\x80\x80z") == 4);
	CHECK(engine::core::CountCodePoints("ab\xE2\x82") == 4); // 'a', 'b', then two stray bytes
}

TEST_CASE("ByteLengthOfCodePoints finds where the first characters end", "[core][utf8]")
{
	const std::string text = "a\xC3\xA9z";
	CHECK(engine::core::ByteLengthOfCodePoints(text, 0) == 0);
	CHECK(engine::core::ByteLengthOfCodePoints(text, 1) == 1);
	CHECK(engine::core::ByteLengthOfCodePoints(text, 2) == 3);
	CHECK(engine::core::ByteLengthOfCodePoints(text, 3) == 4);
	CHECK(engine::core::ByteLengthOfCodePoints(text, 9) == 4);
}

TEST_CASE("AppendUtf8 round-trips every encoded length and replaces what cannot be encoded", "[core][utf8]")
{
	for (const char32_t code : {U'A', char32_t{0xE9}, char32_t{0x416}, char32_t{0x20AC}, char32_t{0x1F600}})
	{
		std::string text;
		engine::core::AppendUtf8(text, code);
		const auto decoded = DecodeUtf8(text);
		CHECK(decoded.codePoint == code);
		CHECK(decoded.length == text.size());
	}
	std::string text;
	engine::core::AppendUtf8(text, 0xD800);
	engine::core::AppendUtf8(text, 0x110000);
	CHECK(text == "\xEF\xBF\xBD\xEF\xBF\xBD");
}

TEST_CASE("ParseCodePointName reads U+XXXX and nothing else", "[core][utf8]")
{
	CHECK(engine::core::ParseCodePointName("U+0416") == char32_t{0x416});
	CHECK(engine::core::ParseCodePointName("u+e9") == char32_t{0xE9});
	CHECK(engine::core::ParseCodePointName("U+10FFFF") == char32_t{0x10FFFF});
	CHECK_FALSE(engine::core::ParseCodePointName("U+").has_value());
	CHECK_FALSE(engine::core::ParseCodePointName("U+110000").has_value());
	CHECK_FALSE(engine::core::ParseCodePointName("U+D800").has_value());
	CHECK_FALSE(engine::core::ParseCodePointName("U+12G4").has_value());
	CHECK_FALSE(engine::core::ParseCodePointName("0416").has_value());
	CHECK_FALSE(engine::core::ParseCodePointName("U+1234567").has_value());
}
