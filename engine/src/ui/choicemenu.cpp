#include "ui/choicemenu.hpp"

#include <algorithm>
#include <utility>

#include "ui/focusnav.hpp"

namespace engine::ui
{
	ChoiceMenu::ChoiceMenu(std::vector<std::string> choices, std::size_t columnCount, bool wrap)
	    : labels(std::move(choices)), enabled(labels.size(), true), columns(std::max<std::size_t>(columnCount, 1)),
	      wraps(wrap)
	{
	}

	void ChoiceMenu::SetEnabled(std::size_t index, bool value)
	{
		if (index >= enabled.size()) return;
		enabled[index] = value;
		// The cursor never rests on a greyed-out choice if another one can take it.
		if (!enabled[cursor] && !chosen)
		{
			for (std::size_t i = 0; i < enabled.size(); ++i)
			{
				if (enabled[i])
				{
					cursor = i;
					break;
				}
			}
		}
	}

	bool ChoiceMenu::Move(input::PadDirection direction)
	{
		if (labels.empty()) return false;

		// Candidates are the enabled choices, at their grid positions; the cursor's own entry is where
		// the move starts.
		std::vector<FocusCandidate> candidates;
		std::vector<std::size_t> indices;
		std::size_t from = 0;
		for (std::size_t i = 0; i < labels.size(); ++i)
		{
			if (!enabled[i] && i != cursor) continue;
			if (i == cursor) from = candidates.size();
			if (!enabled[i]) continue;
			candidates.push_back({.centre = {static_cast<float>(Column(i)), static_cast<float>(Row(i))}});
			indices.push_back(i);
		}
		if (candidates.empty()) return false;
		if (!enabled[cursor])
		{
			// The cursor was on a choice that has since been greyed out: start at the first one left.
			cursor = indices.front();
			return true;
		}

		if (const std::optional<std::size_t> next = PickFocusNeighbour(candidates, from, direction))
		{
			cursor = indices[*next];
			return true;
		}
		if (!wraps) return false;

		// Off the edge: the far end of the same column (Up/Down) or row (Left/Right).
		const bool vertical = direction == input::PadDirection::Up || direction == input::PadDirection::Down;
		const bool towardEnd = direction == input::PadDirection::Up || direction == input::PadDirection::Left;
		std::optional<std::size_t> target;
		for (const std::size_t i : indices)
		{
			const bool sameLine = vertical ? Column(i) == Column(cursor) : Row(i) == Row(cursor);
			if (!sameLine || i == cursor) continue;
			const std::size_t key = vertical ? Row(i) : Column(i);
			const std::size_t best = target ? (vertical ? Row(*target) : Column(*target)) : key;
			if (!target || (towardEnd ? key > best : key < best)) target = i;
		}
		if (!target) return false;
		cursor = *target;
		return true;
	}

	void ChoiceMenu::SetCursor(std::size_t index)
	{
		if (index < labels.size() && enabled[index]) cursor = index;
	}

	bool ChoiceMenu::Confirm()
	{
		if (labels.empty() || !enabled[cursor]) return false;
		chosen = cursor;
		return true;
	}

	void ChoiceMenu::Reset() noexcept
	{
		chosen.reset();
		cancelled = false;
	}
} // namespace engine::ui
