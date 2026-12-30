#include "input/textfield.hpp"

#include <algorithm>

#include "core/utf8.hpp"

namespace engine::input
{
	namespace
	{
		[[nodiscard]] bool IsControl(char32_t codePoint) noexcept
		{
			return codePoint < 0x20 || (codePoint >= 0x7F && codePoint <= 0x9F);
		}
	} // namespace

	bool TextField::Type(std::string_view typed)
	{
		bool added = false;
		while (!typed.empty())
		{
			const core::DecodedCharacter next = core::DecodeUtf8(typed);
			const std::string_view bytes = typed.substr(0, next.length);
			typed.remove_prefix(next.length);
			// An invalid byte decodes to U+FFFD with length 1; a genuine U+FFFD is three bytes and is kept.
			const bool invalid = next.codePoint == core::kReplacementCharacter && next.length == 1;
			if (invalid || IsControl(next.codePoint) || text.size() + bytes.size() > maxBytes) continue;
			text += bytes;
			added = true;
		}
		return added;
	}

	bool TextField::EraseLast()
	{
		if (text.empty()) return false;
		std::size_t start = text.size() - 1;
		// Back up over continuation bytes (10xxxxxx) to the first byte of the character.
		while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0U) == 0x80U) --start;
		text.erase(start);
		return true;
	}

	bool TextField::Update(const Input& input)
	{
		bool changed = Type(input.typed);
		if (input.keyboard.IsDown(Key::Backspace))
		{
			const int interval = std::max(repeatInterval, 1);
			const bool fresh = input.keyboard.WasPressed(Key::Backspace);
			if (fresh) backspaceHeld = 0;
			const bool repeat = backspaceHeld >= repeatDelay && (backspaceHeld - repeatDelay) % interval == 0;
			if (fresh || repeat) changed = EraseLast() || changed;
			++backspaceHeld;
		}
		else
		{
			backspaceHeld = 0;
			// A press that came and went inside one update still erases once.
			if (input.keyboard.WasPressed(Key::Backspace)) changed = EraseLast() || changed;
		}
		return changed;
	}
} // namespace engine::input
