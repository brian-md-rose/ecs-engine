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

	[[nodiscard]] std::string_view PadButtonName(PadButton button) noexcept;
	[[nodiscard]] std::optional<PadButton> FindPadButton(std::string_view name) noexcept;

	// "Up", "Down", "Left" and "Right".
	[[nodiscard]] std::string_view PadDirectionName(PadDirection direction) noexcept;
	[[nodiscard]] std::optional<PadDirection> FindPadDirection(std::string_view name) noexcept;
} // namespace engine::input
