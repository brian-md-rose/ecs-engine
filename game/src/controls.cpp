#include "controls.hpp"

#include <utility>

#include "core/assert.hpp"

namespace game
{
	using engine::grid::Direction;

	namespace
	{
		using engine::input::Key;

		constexpr std::array<const char*, kActionCount> kActionNames = {
		    "MoveUp", "MoveDown", "MoveLeft", "MoveRight", "Pause", "Confirm", "ToggleStressTest"};

		engine::input::ActionId Id(Action action)
		{
			const auto index = static_cast<std::size_t>(action);
			ENGINE_ASSERT(index < kActionCount, "invalid action");
			return index;
		}

		Direction ToDirection(Action action)
		{
			if (action == Action::MoveUp) return Direction::Up;
			if (action == Action::MoveDown) return Direction::Down;
			if (action == Action::MoveLeft) return Direction::Left;
			if (action == Action::MoveRight) return Direction::Right;
			return Direction::None;
		}
	} // namespace

	Controls::Controls()
	{
		using engine::input::PadDirection;
		for (const char* name : kActionNames)
			(void)map.Define(name);

		Bind(Key::Up, Action::MoveUp);
		Bind(Key::Down, Action::MoveDown);
		Bind(Key::Left, Action::MoveLeft);
		Bind(Key::Right, Action::MoveRight);
		Bind(Key::W, Action::MoveUp);
		Bind(Key::S, Action::MoveDown);
		Bind(Key::A, Action::MoveLeft);
		Bind(Key::D, Action::MoveRight);
		Bind(Key::P, Action::Pause);
		Bind(Key::Escape, Action::Pause);
		Bind(Key::Enter, Action::Confirm);
		Bind(Key::Space, Action::Confirm);
		Bind(Key::F1, Action::ToggleStressTest);
		// The d-pad and the left stick are the same thing to the game: a direction.
		map.Bind(Id(Action::MoveUp), PadDirection::Up);
		map.Bind(Id(Action::MoveDown), PadDirection::Down);
		map.Bind(Id(Action::MoveLeft), PadDirection::Left);
		map.Bind(Id(Action::MoveRight), PadDirection::Right);
		BindPad(engine::input::PadButton::South, Action::Confirm);
		BindPad(engine::input::PadButton::Start, Action::Pause);
		BindPad(engine::input::PadButton::Back, Action::Pause);
	}

	void Controls::BindPad(engine::input::PadButton button, Action action)
	{
		ENGINE_ASSERT(static_cast<std::size_t>(button) < engine::input::kPadButtonCount, "invalid pad button");
		map.UnbindEverywhere(button); // a button serves one action here
		map.Bind(Id(action), button);
	}

	void Controls::UnbindPad(engine::input::PadButton button)
	{
		ENGINE_ASSERT(static_cast<std::size_t>(button) < engine::input::kPadButtonCount, "invalid pad button");
		map.UnbindEverywhere(button);
	}

	std::optional<Action> Controls::GetPadBinding(engine::input::PadButton button) const
	{
		ENGINE_ASSERT(static_cast<std::size_t>(button) < engine::input::kPadButtonCount, "invalid pad button");
		const std::vector<engine::input::ActionId> users = map.ActionsUsing(button);
		if (users.empty()) return std::nullopt;
		return static_cast<Action>(users.front());
	}

	void Controls::Bind(Key key, Action action)
	{
		ENGINE_ASSERT(static_cast<std::size_t>(key) < engine::input::kKeyCount, "invalid key");
		map.UnbindEverywhere(key); // a key serves one action here
		map.Bind(Id(action), key);
	}

	void Controls::Unbind(Key key)
	{
		ENGINE_ASSERT(static_cast<std::size_t>(key) < engine::input::kKeyCount, "invalid key");
		map.UnbindEverywhere(key);
	}

	std::optional<Action> Controls::GetBinding(Key key) const
	{
		ENGINE_ASSERT(static_cast<std::size_t>(key) < engine::input::kKeyCount, "invalid key");
		const std::vector<engine::input::ActionId> users = map.ActionsUsing(key);
		if (users.empty()) return std::nullopt;
		return static_cast<Action>(users.front());
	}

	void Controls::Update(const engine::input::Keyboard& keyboard)
	{
		map.Update(keyboard);
		BufferDirections();
	}

	void Controls::Update(const engine::input::Input& input)
	{
		map.Update(input);
		BufferDirections();
	}

	void Controls::BufferDirections()
	{
		// Every new press of a direction counts, even if the action is already held; if two are first pressed in the
		// same update, the later one in Action order wins.
		for (std::size_t a = 0; a < kActionCount; ++a)
		{
			if (!map.HadPress(a)) continue;
			if (const Direction direction = ToDirection(static_cast<Action>(a)); direction != Direction::None)
			{
				bufferedDirection = direction;
			}
		}
	}

	bool Controls::IsHeld(Action action) const
	{
		return map.Held(Id(action));
	}

	bool Controls::WasPressed(Action action) const
	{
		return map.Pressed(Id(action));
	}

	bool Controls::WasReleased(Action action) const
	{
		return map.Released(Id(action));
	}
} // namespace game
