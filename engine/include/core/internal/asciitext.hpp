#pragma once

// Internal: no promise, may change or move in any release (docs/api-stability.md).

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

// Small ASCII case helpers shared by the engine's loaders and the editor, so each does not carry its own copy.
// Only A-Z are folded (std::tolower in the "C" sense); other bytes, including UTF-8, are left alone.
namespace engine::core::detail
{
	[[nodiscard]] inline std::string AsciiLower(std::string_view text)
	{
		std::string lowered(text);
		std::ranges::transform(lowered, lowered.begin(), [](unsigned char c)
		{
			return static_cast<char>(std::tolower(c));
		});
		return lowered;
	}

	// Whether text contains needle, ignoring ASCII case. An empty needle is contained in everything.
	[[nodiscard]] inline bool ContainsNoCase(std::string_view text, std::string_view needle)
	{
		if (needle.empty()) return true;
		const auto same = [](char a, char b)
		{
			return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
		};
		return std::ranges::search(text, needle, same).begin() != text.end();
	}
} // namespace engine::core::detail
