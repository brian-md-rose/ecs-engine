#include "input/actions.hpp"

#include <algorithm>
#include <utility>

#include "core/assert.hpp"
#include "core/log.hpp"
#include "input/names.hpp"

namespace engine::input
{
	namespace
	{
		template <typename T> bool AddUnique(std::vector<T>& list, T value)
		{
			if (std::ranges::find(list, value) != list.end()) return false;
			list.push_back(value);
			return true;
		}

		template <typename T> bool Remove(std::vector<T>& list, T value)
		{
			const auto found = std::ranges::find(list, value);
			if (found == list.end()) return false;
			list.erase(found);
			return true;
		}

		// Reads the array under key as names to look up with find, into out. False if it is there but not an
		// array. A name that does not look up is skipped with a warning.
		template <typename T, typename Find>
		bool ReadList(const core::JsonValue& entry, std::string_view key, std::string_view action, Find find,
		              std::optional<std::vector<T>>& out)
		{
			const core::JsonValue* list = entry.Find(key);
			if (list == nullptr) return true;
			const core::JsonArray* items = list->AsArray();
			if (items == nullptr) return false;
			std::vector<T> result;
			for (const core::JsonValue& item : *items)
			{
				const std::optional<std::string_view> name = item.AsString();
				const std::optional<T> value = name ? find(*name) : std::nullopt;
				if (!value)
				{
					core::LogWarning("input bindings: unknown name in " + std::string(key) + " of action " +
					                 std::string(action));
					continue;
				}
				AddUnique(result, *value);
			}
			out = std::move(result);
			return true;
		}
	} // namespace

	ActionMap::Action& ActionMap::At(ActionId action)
	{
		ENGINE_ASSERT(action < actions.size(), "unknown action");
		return actions[action];
	}

	const ActionMap::Action& ActionMap::At(ActionId action) const
	{
		ENGINE_ASSERT(action < actions.size(), "unknown action");
		return actions[action];
	}

	ActionId ActionMap::Define(std::string_view name)
	{
		if (const std::optional<ActionId> existing = Find(name)) return *existing;
		Action action;
		action.name = std::string(name);
		actions.push_back(std::move(action));
		return actions.size() - 1;
	}

	std::optional<ActionId> ActionMap::Find(std::string_view name) const
	{
		for (std::size_t i = 0; i < actions.size(); ++i)
		{
			if (actions[i].name == name) return i;
		}
		return std::nullopt;
	}

	const std::string& ActionMap::Name(ActionId action) const
	{
		return At(action).name;
	}

	bool ActionMap::Bind(ActionId action, Key key)
	{
		return AddUnique(At(action).keys, key);
	}

	bool ActionMap::Bind(ActionId action, PadButton button)
	{
		return AddUnique(At(action).buttons, button);
	}

	bool ActionMap::Bind(ActionId action, PadDirection direction)
	{
		return AddUnique(At(action).directions, direction);
	}

	bool ActionMap::Unbind(ActionId action, Key key)
	{
		return Remove(At(action).keys, key);
	}

	bool ActionMap::Unbind(ActionId action, PadButton button)
	{
		return Remove(At(action).buttons, button);
	}

	bool ActionMap::Unbind(ActionId action, PadDirection direction)
	{
		return Remove(At(action).directions, direction);
	}

	void ActionMap::ClearBindings(ActionId action)
	{
		Action& target = At(action);
		target.keys.clear();
		target.buttons.clear();
		target.directions.clear();
	}

	void ActionMap::UnbindEverywhere(Key key)
	{
		for (Action& action : actions)
			Remove(action.keys, key);
	}

	void ActionMap::UnbindEverywhere(PadButton button)
	{
		for (Action& action : actions)
			Remove(action.buttons, button);
	}

	void ActionMap::UnbindEverywhere(PadDirection direction)
	{
		for (Action& action : actions)
			Remove(action.directions, direction);
	}

	std::span<const Key> ActionMap::Keys(ActionId action) const
	{
		return At(action).keys;
	}

	std::span<const PadButton> ActionMap::PadButtons(ActionId action) const
	{
		return At(action).buttons;
	}

	std::span<const PadDirection> ActionMap::PadDirections(ActionId action) const
	{
		return At(action).directions;
	}

	std::vector<ActionId> ActionMap::ActionsUsing(Key key) const
	{
		std::vector<ActionId> found;
		for (std::size_t i = 0; i < actions.size(); ++i)
		{
			if (std::ranges::find(actions[i].keys, key) != actions[i].keys.end()) found.push_back(i);
		}
		return found;
	}

	std::vector<ActionId> ActionMap::ActionsUsing(PadButton button) const
	{
		std::vector<ActionId> found;
		for (std::size_t i = 0; i < actions.size(); ++i)
		{
			if (std::ranges::find(actions[i].buttons, button) != actions[i].buttons.end()) found.push_back(i);
		}
		return found;
	}

	std::vector<ActionId> ActionMap::ActionsUsing(PadDirection direction) const
	{
		std::vector<ActionId> found;
		for (std::size_t i = 0; i < actions.size(); ++i)
		{
			if (std::ranges::find(actions[i].directions, direction) != actions[i].directions.end()) found.push_back(i);
		}
		return found;
	}

	void ActionMap::Update(const Keyboard& keyboard, double seconds)
	{
		Apply(keyboard, nullptr, seconds);
	}

	void ActionMap::Update(const Input& input, double seconds)
	{
		Apply(input.keyboard, &input, seconds);
	}

	void ActionMap::Apply(const Keyboard& keyboard, const Input* input, double seconds)
	{
		const auto step = static_cast<float>(std::max(seconds, 0.0));
		for (Action& action : actions)
		{
			bool down = false;
			bool anyPressed = false;
			for (const Key key : action.keys)
			{
				down = down || keyboard.IsDown(key);
				anyPressed = anyPressed || keyboard.WasPressed(key);
			}
			if (input != nullptr)
			{
				for (const PadButton button : action.buttons)
				{
					down = down || input->PadDown(button);
					anyPressed = anyPressed || input->PadPressed(button);
				}
				// The d-pad and the left stick are the same thing: a direction.
				for (const PadDirection direction : action.directions)
				{
					down = down || input->PadDirectionHeld(direction);
					anyPressed = anyPressed || input->PadPushed(direction);
				}
			}

			const bool wasHeld = action.held;
			action.held = down;
			// anyPressed rather than held && !wasHeld, so a tap that went down and up between two updates still counts.
			action.pressed = anyPressed && !wasHeld;
			action.released = (wasHeld || action.pressed) && !action.held;
			action.hadPress = anyPressed;

			action.repeated = action.pressed;
			// A fresh hold starts the delay, also one that began without a press (a key already down when it was
			// bound).
			if (action.pressed || (action.held && !wasHeld))
			{
				action.repeatTimer = repeatDelay;
			}
			else if (action.held && wasHeld && repeatInterval > 0)
			{
				action.repeatTimer -= step;
				if (action.repeatTimer <= 0)
				{
					action.repeated = true;
					action.repeatTimer += repeatInterval;
					if (action.repeatTimer <= 0) action.repeatTimer = repeatInterval; // a long update fires once
				}
			}
		}
	}

	bool ActionMap::Held(ActionId action) const
	{
		return At(action).held;
	}

	bool ActionMap::Pressed(ActionId action) const
	{
		return At(action).pressed;
	}

	bool ActionMap::Released(ActionId action) const
	{
		return At(action).released;
	}

	bool ActionMap::HadPress(ActionId action) const
	{
		return At(action).hadPress;
	}

	bool ActionMap::Repeated(ActionId action) const
	{
		return At(action).repeated;
	}

	core::JsonValue ActionMap::ToJson() const
	{
		core::JsonValue entries = core::JsonValue::Object();
		for (const Action& action : actions)
		{
			core::JsonValue keys = core::JsonValue::Array();
			for (const Key key : action.keys)
				keys.Append(KeyName(key));
			core::JsonValue buttons = core::JsonValue::Array();
			for (const PadButton button : action.buttons)
				buttons.Append(PadButtonName(button));
			core::JsonValue directions = core::JsonValue::Array();
			for (const PadDirection direction : action.directions)
				directions.Append(PadDirectionName(direction));
			core::JsonValue entry = core::JsonValue::Object();
			entry.Set("keys", std::move(keys));
			entry.Set("padButtons", std::move(buttons));
			entry.Set("padDirections", std::move(directions));
			entries.Set(action.name, std::move(entry));
		}
		core::JsonValue root = core::JsonValue::Object();
		root.Set("version", 1);
		root.Set("actions", std::move(entries));
		return root;
	}

	bool ActionMap::FromJson(const core::JsonValue& value)
	{
		const core::JsonValue* entries = value.Find("actions");
		if (entries == nullptr || !entries->IsObject()) return false;

		struct Loaded
		{
			ActionId action = 0;
			std::optional<std::vector<Key>> keys;
			std::optional<std::vector<PadButton>> buttons;
			std::optional<std::vector<PadDirection>> directions;
		};
		std::vector<Loaded> loaded;
		for (const auto& [name, entry] : *entries->AsObject())
		{
			const std::optional<ActionId> action = Find(name);
			if (!action) continue; // an action this game no longer has
			if (!entry.IsObject()) return false;
			Loaded one;
			one.action = *action;
			if (!ReadList<Key>(entry, "keys", name, FindKey, one.keys) ||
			    !ReadList<PadButton>(entry, "padButtons", name, FindPadButton, one.buttons) ||
			    !ReadList<PadDirection>(entry, "padDirections", name, FindPadDirection, one.directions))
				return false;
			loaded.push_back(std::move(one));
		}

		// Only now, with the whole file read, change anything.
		for (Loaded& one : loaded)
		{
			Action& target = At(one.action);
			if (one.keys) target.keys = std::move(*one.keys);
			if (one.buttons) target.buttons = std::move(*one.buttons);
			if (one.directions) target.directions = std::move(*one.directions);
		}
		return true;
	}

	bool ActionMap::Save(const std::filesystem::path& file) const
	{
		return core::WriteJson(file, ToJson());
	}

	bool ActionMap::Load(const std::filesystem::path& file)
	{
		core::JsonResult result = core::LoadJson(file);
		if (!result.value) return false;
		return FromJson(*result.value);
	}
} // namespace engine::input
