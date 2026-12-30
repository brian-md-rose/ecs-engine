#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <string>
#include <string_view>

#include "input/input.hpp"

// A single line of text being edited from the keyboard, with no drawing: the text, a limit in bytes, and one Update
// per game update that applies typing and a repeating Backspace. Everything works on whole UTF-8 characters, so the
// text stays valid. See docs/input-actions.md.
namespace engine::input
{
	struct TextField
	{
		std::string text;
		std::size_t maxBytes = 64; // typed text never makes `text` longer than this
		int repeatDelay = 20;      // updates Backspace is held before it starts repeating
		int repeatInterval = 3;    // updates between repeats once it has started (at least 1)

		// Applies what `input` saw this update: appends `input.typed` (control characters and bytes that are not
		// valid UTF-8 are dropped, and a character that would not fit under `maxBytes` is skipped), then erases one
		// character for a Backspace press, and again each repeatInterval updates after repeatDelay while it stays
		// held. Call it once per update, with the Backspace edge from that update. Returns true if `text` changed.
		bool Update(const Input& input);

		// Appends `typed` as Update does. Returns true if anything was added.
		bool Type(std::string_view typed);

		// Removes the last whole character; false if the text is empty.
		bool EraseLast();

	private:
		int backspaceHeld = 0; // updates Backspace has been held for
	};
} // namespace engine::input
