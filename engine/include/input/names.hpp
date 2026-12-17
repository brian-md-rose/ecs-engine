#pragma once

#include <optional>
#include <string_view>

#include "input/gamepad.hpp"
#include "input/keyboard.hpp"

namespace engine::input
{
	// The names keys and pad buttons go by in files (saved key bindings) and in a rebinding screen's text. They are
	// the enumerator names ("Space", "Enter", "Num1", "PageUp") for keys, and "South", "Start", "L1", "DUp" and so
	// on for pad buttons, so they are not a label for a player (see PadButtonLabel for that).
	[[nodiscard]] std::string_view KeyName(Key key) noexcept;
	[[nodiscard]] std::optional<Key> FindKey(std::string_view name) noexcept;

	// What to show a player for a key, upper case like PadButtonLabel to suit a pixel font: "SPACE", "PAGE UP", "ESC",
	// "1" (not "NUM1"), "W". Unlike KeyName this is for display only, so do not save it; FindKeyByLabel reads it back
	// (any case) for a text field, and the pair round-trips for every key. A game that needs another language or
	// wording can keep its own table keyed by Key.
	[[nodiscard]] std::string_view KeyLabel(Key key) noexcept;
	[[nodiscard]] std::optional<Key> FindKeyByLabel(std::string_view label) noexcept;

	[[nodiscard]] std::string_view PadButtonName(PadButton button) noexcept;
	[[nodiscard]] std::optional<PadButton> FindPadButton(std::string_view name) noexcept;

	// "Up", "Down", "Left" and "Right".
	[[nodiscard]] std::string_view PadDirectionName(PadDirection direction) noexcept;
	[[nodiscard]] std::optional<PadDirection> FindPadDirection(std::string_view name) noexcept;
} // namespace engine::input
