#include "input/names.hpp"

#include <array>

namespace engine::input
{
	namespace
	{
#define ENGINE_KEY_NAME_ENTRY(name, sdl) #name,
		constexpr std::array<std::string_view, kKeyCount> kKeyNames = {{ENGINE_KEY_LIST(ENGINE_KEY_NAME_ENTRY)}};
#undef ENGINE_KEY_NAME_ENTRY

		constexpr std::array<std::string_view, kPadButtonCount> kPadButtonNames = {{
		    "South", "East",   "West",   "North", "Start", "Back",  "L1",
		    "R1",    "LStick", "RStick", "DUp",   "DDown", "DLeft", "DRight"}};

		constexpr std::size_t kPadDirectionCount = static_cast<std::size_t>(PadDirection::Right) + 1;
		constexpr std::array<std::string_view, kPadDirectionCount> kPadDirectionNames = {{"Up", "Down", "Left", "Right"}};

		// A name missing from a list above (a value added to its enum) is an empty string, which would not compile away
		// silently.
		constexpr bool AllNamed(const auto& names)
		{
			for (const std::string_view name : names)
			{
				if (name.empty()) return false;
			}
			return true;
		}
		static_assert(AllNamed(kKeyNames) && AllNamed(kPadButtonNames) && AllNamed(kPadDirectionNames),
		              "every key, pad button and pad direction needs a name in input/names.cpp");
	} // namespace

	std::string_view KeyName(Key key) noexcept
	{
		const auto index = static_cast<std::size_t>(key);
		return index < kKeyNames.size() ? kKeyNames[index] : std::string_view{};
	}

	std::optional<Key> FindKey(std::string_view name) noexcept
	{
		for (std::size_t i = 0; i < kKeyNames.size(); ++i)
		{
			if (kKeyNames[i] == name) return static_cast<Key>(i);
		}
		return std::nullopt;
	}

	std::string_view PadButtonName(PadButton button) noexcept
	{
		const auto index = static_cast<std::size_t>(button);
		return index < kPadButtonNames.size() ? kPadButtonNames[index] : std::string_view{};
	}

	std::optional<PadButton> FindPadButton(std::string_view name) noexcept
	{
		for (std::size_t i = 0; i < kPadButtonNames.size(); ++i)
		{
			if (kPadButtonNames[i] == name) return static_cast<PadButton>(i);
		}
		return std::nullopt;
	}

	std::string_view PadDirectionName(PadDirection direction) noexcept
	{
		const auto index = static_cast<std::size_t>(direction);
		return index < kPadDirectionNames.size() ? kPadDirectionNames[index] : std::string_view{};
	}

	std::optional<PadDirection> FindPadDirection(std::string_view name) noexcept
	{
		for (std::size_t i = 0; i < kPadDirectionNames.size(); ++i)
		{
			if (kPadDirectionNames[i] == name) return static_cast<PadDirection>(i);
		}
		return std::nullopt;
	}
} // namespace engine::input
