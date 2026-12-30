#include <catch2/catch_test_macros.hpp>

#include <string>

#include "input/textfield.hpp"

using namespace engine::input;

namespace
{
	// One update: the keys and text the platform delivered, then the engine's end-of-update call.
	bool Step(TextField& field, Input& input)
	{
		const bool changed = field.Update(input);
		input.EndUpdate();
		return changed;
	}
} // namespace

TEST_CASE("TextField appends typed text", "[input][textfield]")
{
	TextField field;
	Input input;
	input.OnText("Ada");
	CHECK(Step(field, input));
	input.OnText(" L");
	CHECK(Step(field, input));
	CHECK(field.text == "Ada L");
	CHECK_FALSE(Step(field, input)); // nothing typed
}

TEST_CASE("TextField keeps whole multi-byte characters under the limit", "[input][textfield]")
{
	TextField field;
	field.maxBytes = 5;
	// "é" is 2 bytes, "日" is 3.
	CHECK(field.Type("\xC3\xA9\xE6\x97\xA5")); // 5 bytes: fits exactly
	CHECK(field.text == "\xC3\xA9\xE6\x97\xA5");
	CHECK_FALSE(field.Type("a"));

	TextField tight;
	tight.maxBytes = 4;
	tight.Type("ab\xE6\x97\xA5" "c"); // the limit falls inside the third character: it is skipped, not cut
	CHECK(tight.text == "abc");
}

TEST_CASE("TextField drops control characters and invalid bytes", "[input][textfield]")
{
	TextField field;
	// Tab, newline, carriage return, ESC, DEL, a C1 control (U+0085) and a stray 0xFF, between the letters a to h.
	const std::string mixed = std::string("a\tb\nc\r") + "d\x1B" + "e\x7F" + "f\xC2\x85" + "g\xFF" + "h";
	field.Type(mixed);
	CHECK(field.text == "abcdefgh");
	field.Type("\xEF\xBF\xBD"); // a real U+FFFD is kept
	CHECK(field.text == "abcdefgh\xEF\xBF\xBD");
}

TEST_CASE("TextField erases a whole character", "[input][textfield]")
{
	TextField field;
	field.text = "a\xC3\xA9\xE6\x97\xA5";
	CHECK(field.EraseLast());
	CHECK(field.text == "a\xC3\xA9");
	CHECK(field.EraseLast());
	CHECK(field.text == "a");
	CHECK(field.EraseLast());
	CHECK_FALSE(field.EraseLast());
	CHECK(field.text.empty());
}

TEST_CASE("Backspace erases once, then repeats while held", "[input][textfield]")
{
	TextField field;
	field.repeatDelay = 3;
	field.repeatInterval = 2;
	field.text = "abcdefghij";
	Input input;

	input.keyboard.OnKeyDown(Key::Backspace);
	CHECK(Step(field, input)); // press: erases
	CHECK(field.text.size() == 9);
	CHECK_FALSE(Step(field, input)); // held 1
	CHECK_FALSE(Step(field, input)); // held 2
	CHECK(field.text.size() == 9);
	CHECK(Step(field, input)); // held 3: first repeat
	CHECK(field.text.size() == 8);
	CHECK_FALSE(Step(field, input)); // 4
	CHECK(Step(field, input));       // 5
	CHECK(field.text.size() == 7);

	input.keyboard.OnKeyUp(Key::Backspace);
	CHECK_FALSE(Step(field, input));
	CHECK(field.text.size() == 7);

	// A new press starts the count again.
	input.keyboard.OnKeyDown(Key::Backspace);
	CHECK(Step(field, input));
	CHECK(field.text.size() == 6);
	CHECK_FALSE(Step(field, input));
}

TEST_CASE("A repeatDelay of 0 erases on the press and then every interval", "[input][textfield]")
{
	TextField field;
	field.repeatDelay = 0;
	field.repeatInterval = 2;
	field.text = "abcdef";
	Input input;
	input.keyboard.OnKeyDown(Key::Backspace);
	CHECK(Step(field, input)); // press
	CHECK(field.text.size() == 5);
	CHECK_FALSE(Step(field, input));
	CHECK(Step(field, input));
	CHECK(field.text.size() == 4);
}

TEST_CASE("A Backspace tap inside one update still erases", "[input][textfield]")
{
	TextField field;
	field.text = "ab";
	Input input;
	input.keyboard.OnKeyDown(Key::Backspace);
	input.keyboard.OnKeyUp(Key::Backspace);
	CHECK(Step(field, input));
	CHECK(field.text == "a");
}
