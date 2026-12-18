#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.hpp"
#include "input/gamepad.hpp"
#include "input/input.hpp"
#include "input/keyboard.hpp"

namespace engine::input
{
	// An action is a number the game gets from Define, in order from 0, so a game with an enum of actions defines
	// them in the enum's order and casts.
	using ActionId = std::size_t;

	// What the player means (Confirm, MoveUp, Pause), separate from the keys and buttons that mean it. Several keys,
	// pad buttons and pad directions can be bound to one action, and one key can serve several actions. Call
	// Update once at the start of each game update, then ask about actions for the rest of it:
	//
	//     enum class Action { MoveUp, MoveDown, Confirm, Count };
	//     input::ActionMap actions;
	//     actions.Define("MoveUp");  actions.Define("MoveDown");  actions.Define("Confirm");   // in enum order
	//     actions.Bind(0, input::Key::Up);  actions.Bind(0, input::Key::W);  actions.Bind(0, input::PadDirection::Up);
	//     actions.Bind(2, input::PadButton::South);
	//     ...
	//     actions.Update(*context.input, context.dt);
	//     if (actions.Pressed(2)) Accept();
	//     if (actions.Repeated(1)) cursor.Down();     // a menu: once, then again and again while it is held
	//
	// Bindings can be changed at any time, even with keys held: the state is worked out afresh from the devices on
	// the next Update. They can be saved to a file and loaded back (ToJson, Save), by action name, so a game that
	// adds an action later keeps its players' other bindings.
	class ActionMap
	{
	public:
		// Repeat for Repeated: it fires on the press, then after repeatDelay seconds held, then every repeatInterval
		// seconds. An interval of 0 or less turns the repeating off (Repeated is then the same as Pressed).
		float repeatDelay = 0.4f;
		float repeatInterval = 0.1f;

		// Adds an action called name and returns its id, or the id it already has. Names are what files use.
		ActionId Define(std::string_view name);
		[[nodiscard]] std::optional<ActionId> Find(std::string_view name) const;
		[[nodiscard]] const std::string& Name(ActionId action) const;
		[[nodiscard]] std::size_t Count() const noexcept { return actions.size(); }

		// Binds a key, pad button or pad direction to action, in addition to what it has. A pad direction is the d-pad
		// or the left stick, whichever (Input::PadDirectionHeld). False if it was already bound to this action.
		bool Bind(ActionId action, Key key);
		bool Bind(ActionId action, PadButton button);
		bool Bind(ActionId action, PadDirection direction);

		// False if it was not bound to this action.
		bool Unbind(ActionId action, Key key);
		bool Unbind(ActionId action, PadButton button);
		bool Unbind(ActionId action, PadDirection direction);

		// Removes every binding of one action, or of a key or button from all actions.
		void ClearBindings(ActionId action);
		void UnbindEverywhere(Key key);
		void UnbindEverywhere(PadButton button);
		void UnbindEverywhere(PadDirection direction);

		[[nodiscard]] std::span<const Key> Keys(ActionId action) const;
		[[nodiscard]] std::span<const PadButton> PadButtons(ActionId action) const;
		[[nodiscard]] std::span<const PadDirection> PadDirections(ActionId action) const;

		// The actions a key or button is bound to, for a rebinding screen to show a clash.
		[[nodiscard]] std::vector<ActionId> ActionsUsing(Key key) const;
		[[nodiscard]] std::vector<ActionId> ActionsUsing(PadButton button) const;
		[[nodiscard]] std::vector<ActionId> ActionsUsing(PadDirection direction) const;

		// Reads this update's devices. seconds is the time the update covers, for Repeated. The keyboard-only form
		// ignores pads.
		void Update(const Keyboard& keyboard, double seconds = 0);
		void Update(const Input& input, double seconds = 0);

		// At least one bound input is down.
		[[nodiscard]] bool Held(ActionId action) const;
		// Went from not held to held since the last update (including a tap that is already over). Pressing a second
		// key of an action that is already held does not count.
		[[nodiscard]] bool Pressed(ActionId action) const;
		// Went from held to not held since the last update.
		[[nodiscard]] bool Released(ActionId action) const;
		// Any bound input went down since the last update, even if the action was already held by another one.
		[[nodiscard]] bool HadPress(ActionId action) const;
		// Pressed, or held long enough for a repeat to fall in this update.
		[[nodiscard]] bool Repeated(ActionId action) const;

		// The bindings as JSON, by action name:
		//   { "version": 1, "actions": { "Confirm": { "keys": ["Enter", "Space"], "padButtons": ["South"],
		//                                              "padDirections": [] } } }
		[[nodiscard]] core::JsonValue ToJson() const;

		// Replaces the bindings of every defined action that value lists, for each of keys, padButtons and
		// padDirections it gives (one it leaves out is kept as it is). Actions in the file that are not defined
		// are ignored, as are names of keys or buttons the engine does not know (with a warning); defined actions
		// the file does not list keep their bindings. False, and nothing changed, if value is not in this shape.
		bool FromJson(const core::JsonValue& value);

		// ToJson to a file, and FromJson from one. Load is false if the file is missing or does not read.
		[[nodiscard]] bool Save(const std::filesystem::path& file) const;
		bool Load(const std::filesystem::path& file);

	private:
		struct Action
		{
			std::string name;
			std::vector<Key> keys;
			std::vector<PadButton> buttons;
			std::vector<PadDirection> directions;
			bool held = false;
			bool pressed = false;
			bool released = false;
			bool hadPress = false;
			bool repeated = false;
			float repeatTimer = 0;
		};

		void Apply(const Keyboard& keyboard, const Input* input, double seconds);
		[[nodiscard]] Action& At(ActionId action);
		[[nodiscard]] const Action& At(ActionId action) const;

		std::vector<Action> actions;
	};
} // namespace engine::input
