#include "input/input.hpp"

#include <algorithm>
#include <cmath>

namespace engine::input
{
	void Input::ReleaseAll()
	{
		keyboard.ReleaseAll();
		mouse.ReleaseAll();
		for (Gamepad& pad : pads)
		{
			pad.ReleaseAll();
		}
		typed.clear();
	}

	void Input::EndUpdate()
	{
		keyboard.EndUpdate();
		mouse.EndUpdate();
		for (Gamepad& pad : pads)
		{
			pad.EndUpdate();
		}
		typed.clear();
	}

	bool Input::PadDown(PadButton button) const
	{
		return std::ranges::any_of(pads, [button](const Gamepad& pad)
		{
			return pad.connected && pad.IsDown(button);
		});
	}

	bool Input::PadPressed(PadButton button) const
	{
		return std::ranges::any_of(pads, [button](const Gamepad& pad)
		{
			return pad.connected && pad.WasPressed(button);
		});
	}

	bool Input::PadReleased(PadButton button) const
	{
		return std::ranges::any_of(pads, [button](const Gamepad& pad)
		{
			return pad.WasReleased(button); // also a pad that has just been unplugged
		});
	}

	bool Input::PadPushed(PadDirection direction) const
	{
		return std::ranges::any_of(pads, [direction](const Gamepad& pad)
		{
			return pad.connected && pad.DirectionWasPushed(direction);
		});
	}

	bool Input::PadDirectionHeld(PadDirection direction) const
	{
		return std::ranges::any_of(pads, [direction](const Gamepad& pad)
		{
			return pad.connected && pad.DirectionHeld(direction);
		});
	}

	namespace
	{
		Stick SumRight(const std::array<Gamepad, kMaxPads>& pads, bool raw)
		{
			float x = 0.0f;
			float y = 0.0f;
			for (const Gamepad& pad : pads)
			{
				if (!pad.connected) continue;
				const Stick stick = raw ? pad.RawRight() : pad.Right();
				x += stick.x;
				y += stick.y;
			}
			return {.x = x, .y = y};
		}

		Stick Clamped(Stick sum)
		{
			float x = sum.x;
			float y = sum.y;
			const float length = std::hypot(x, y);
			if (length > 1.0f)
			{
				x /= length;
				y /= length;
			}
			return {.x = x, .y = y};
		}
	} // namespace

	Stick Input::PadRightStick() const
	{
		return Clamped(SumRight(pads, false));
	}

	Stick Input::PadRawRightStick() const
	{
		return Clamped(SumRight(pads, true));
	}

	PadFamily Input::PadFamilyInUse() const
	{
		for (const Gamepad& pad : pads)
		{
			if (pad.connected) return pad.family;
		}
		return PadFamily::Generic;
	}
} // namespace engine::input
