#include "input/names.hpp"

#include <array>

namespace engine::input
{
	namespace
	{
#define ENGINE_KEY_NAME_ENTRY(name, sdl) #name,
		constexpr std::array<std::string_view, kKeyCount> kKeyNames = {{ENGINE_KEY_LIST(ENGINE_KEY_NAME_ENTRY)}};
#undef ENGINE_KEY_NAME_ENTRY

		constexpr std::array<std::string_view, kPadButtonCount> kPadButtonNames = {
		    {"South", "East", "West", "North", "Start", "Back", "L1", "R1", "LStick", "RStick", "DUp", "DDown", "DLeft",
		     "DRight"}};

		constexpr std::size_t kPadDirectionCount = static_cast<std::size_t>(PadDirection::Right) + 1;
		constexpr std::array<std::string_view, kPadDirectionCount> kPadDirectionNames = {
		    {"Up", "Down", "Left", "Right"}};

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

	namespace
	{
		struct LabelBuf
		{
			std::array<char, 12> text{};
			std::size_t length = 0;
		};

		constexpr char Upper(char c) noexcept
		{
			return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
		}

		constexpr LabelBuf MakeLabel(std::string_view name) noexcept
		{
			// Display wording that differs from the enumerator name.
			if (name.size() == 4 && name.substr(0, 3) == "Num")
				name = name.substr(3);
			else if (name == "PageUp")
				name = "Page Up";
			else if (name == "PageDown")
				name = "Page Down";
			else if (name == "Escape")
				name = "Esc";
			LabelBuf buf;
			for (const char c : name)
				buf.text[buf.length++] = Upper(c);
			return buf;
		}

		constexpr std::array<LabelBuf, kKeyCount> MakeKeyLabels() noexcept
		{
			std::array<LabelBuf, kKeyCount> labels{};
			for (std::size_t i = 0; i < kKeyCount; ++i)
				labels[i] = MakeLabel(kKeyNames[i]);
			return labels;
		}
		constexpr std::array<LabelBuf, kKeyCount> kKeyLabels = MakeKeyLabels();

		bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept
		{
			if (a.size() != b.size()) return false;
			for (std::size_t i = 0; i < a.size(); ++i)
			{
				if (Upper(a[i]) != Upper(b[i])) return false;
			}
			return true;
		}
	} // namespace

	std::string_view KeyLabel(Key key) noexcept
	{
		const auto index = static_cast<std::size_t>(key);
		return index < kKeyLabels.size() ? std::string_view(kKeyLabels[index].text.data(), kKeyLabels[index].length)
		                                 : std::string_view{};
	}

	std::optional<Key> FindKeyByLabel(std::string_view label) noexcept
	{
		for (std::size_t i = 0; i < kKeyLabels.size(); ++i)
		{
			if (EqualsIgnoreCase(KeyLabel(static_cast<Key>(i)), label)) return static_cast<Key>(i);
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
