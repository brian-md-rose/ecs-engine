#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "input/gamepad.hpp"

namespace engine::ui
{
	// A list of choices with a cursor: yes/no, a command menu, a list of items. Pure state; the game feeds
	// it directions and the confirm and cancel buttons, and draws the rows and the cursor itself (one Text
	// per row, a marker next to row Cursor()). Moves go through PickFocusNeighbour (ui/focusnav.hpp), so
	// a menu with several columns steers the way focus on buttons does: the nearest choice that way.
	//
	//     ui::ChoiceMenu menu({"Yes", "No"});
	//     if (up) menu.Move(input::PadDirection::Up);
	//     if (confirm) menu.Confirm();       // menu.Chosen() is now the index
	//     if (cancel) menu.Cancel();         // menu.Cancelled() is now true
	class ChoiceMenu
	{
		std::vector<std::string> labels;
		std::vector<bool> enabled;
		std::size_t columns = 1;
		std::size_t cursor = 0;
		bool wraps = true;
		std::optional<std::size_t> chosen{};
		bool cancelled = false;

	public:
		ChoiceMenu() = default;

		// The rows fill columns left to right, then down. wrap: a move off the edge continues from the other
		// end of the same column or row, rather than stopping.
		explicit ChoiceMenu(std::vector<std::string> choices, std::size_t columnCount = 1, bool wrap = true);

		// A greyed-out choice is skipped by the cursor and can't be confirmed.
		void SetEnabled(std::size_t index, bool value);

		// Moves the cursor toward direction; false if there was nowhere to go.
		bool Move(input::PadDirection direction);

		// Puts the cursor on index, if it is a choice that can be picked.
		void SetCursor(std::size_t index);

		// Picks the choice under the cursor: Chosen() becomes its index. Returns false for a disabled
		// choice or an empty menu.
		bool Confirm();

		// Backs out: Cancelled() becomes true.
		void Cancel() noexcept { cancelled = true; }

		// Opens the menu again: nothing chosen or cancelled, the cursor kept.
		void Reset() noexcept;

		[[nodiscard]] std::size_t Cursor() const noexcept { return cursor; }
		[[nodiscard]] std::size_t Size() const noexcept { return labels.size(); }
		[[nodiscard]] const std::string& Label(std::size_t index) const { return labels.at(index); }
		[[nodiscard]] bool Enabled(std::size_t index) const { return index < enabled.size() && enabled[index]; }
		[[nodiscard]] std::optional<std::size_t> Chosen() const noexcept { return chosen; }
		[[nodiscard]] bool Cancelled() const noexcept { return cancelled; }
		[[nodiscard]] std::size_t Column(std::size_t index) const noexcept { return index % columns; }
		[[nodiscard]] std::size_t Row(std::size_t index) const noexcept { return index / columns; }
	};
} // namespace engine::ui
