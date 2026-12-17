#pragma once
// Provisional: may change in a minor release.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>

#include "ecs/typeregistry.hpp"

// String tables with language switching. A game asks for text by key ("menu.start") instead of writing the words
// into code, and the player's language picks which words come back.
//
//     data::Localization text;
//     ecs::Issues issues;
//     if (!text.Load("assets/text", issues)) ReportAndStop(issues);   // assets/text/en.json, fr.json, ...
//     text.SetLanguage("fr");
//     DrawText(text.Text("menu.start"));                               // "Commencer"
//     DrawText(text.Format("hud.score", {"120"}));                     // "Score : {0}" -> "Score : 120"
//
// A file is { "name": "Français", "strings": { "menu.start": "Commencer", ... } } and is called <language id>.json.
// The text is UTF-8, so any script the game's font has glyphs for works (the stock font is ASCII only; the engine
// supports Latin, Greek and Cyrillic). A key with no text in the current language falls back to the fallback
// language, then to the key itself, so a missing translation shows up in the game instead of as a blank.
// Not thread-safe: Text records missing keys, so call it from one thread (or guard it yourself).
namespace engine::data
{
	class Localization
	{
	public:
		Localization() = default;
		// A copy has its own languages, so its cached pointers are re-pointed at them.
		Localization(const Localization& other) { *this = other; }
		Localization& operator=(const Localization& other);
		// A move keeps the map's nodes, so the target's pointers stay right; the source is left empty (Text returns keys).
		Localization(Localization&& other) noexcept { *this = std::move(other); }
		Localization& operator=(Localization&& other) noexcept;
		~Localization() = default;

		// Reads every <language id>.json in folder (through the current AssetSource). Only if all of them are good
		// does anything change; otherwise the languages already loaded stay and issues says what is wrong. Keys that
		// the fallback language has and another lacks are warnings. The current language is kept if it is still
		// there; else the fallback becomes current. The fallback is the language set by SetFallback, "en" if there
		// is one, else the first by id.
		bool Load(const std::filesystem::path& folder, ecs::Issues& issues);

		// The language ids loaded, sorted.
		[[nodiscard]] std::vector<std::string> Languages() const;
		// The name a language calls itself ("Français"), or its id if its file has no "name".
		[[nodiscard]] std::string_view DisplayName(std::string_view id) const;
		[[nodiscard]] bool HasLanguage(std::string_view id) const;

		// Makes id the current language. False, and no change, if it is not loaded.
		bool SetLanguage(std::string_view id);
		[[nodiscard]] const std::string& Language() const noexcept { return current; }
		// The language to use for keys the current one lacks. False if it is not loaded.
		bool SetFallback(std::string_view id);
		[[nodiscard]] const std::string& Fallback() const noexcept { return fallback; }

		[[nodiscard]] bool Has(std::string_view key) const;

		// The text for key: current language, else the fallback, else key itself (recorded in MissingKeys). The view
		// stays valid until the next Load.
		[[nodiscard]] std::string_view Text(std::string_view key) const;

		// Text with {0}, {1}, ... replaced by args. "{{" and "}}" are literal braces. A placeholder with no argument
		// is left as written.
		[[nodiscard]] std::string Format(std::string_view key, std::initializer_list<std::string_view> args) const;

		// Keys asked for that no language had, for a debug panel or a log at exit.
		[[nodiscard]] const std::set<std::string, std::less<>>& MissingKeys() const noexcept { return missing; }

		// Counts the changes that alter what Text returns (a Load, SetLanguage or SetFallback), so something built
		// from the text can tell it is stale.
		[[nodiscard]] std::uint64_t Generation() const noexcept { return generation; }

	private:
		struct Hash
		{
			using is_transparent = void;
			[[nodiscard]] std::size_t operator()(std::string_view text) const noexcept
			{
				return std::hash<std::string_view>{}(text);
			}
		};
		struct Strings
		{
			std::string name;
			std::unordered_map<std::string, std::string, Hash, std::equal_to<>> byKey;
		};

		[[nodiscard]] const std::string* Lookup(const Strings* language, std::string_view key) const;
		void Refresh();

		std::unordered_map<std::string, Strings, Hash, std::equal_to<>> languages;
		const Strings* currentStrings = nullptr;  // into languages; refreshed whenever either changes
		const Strings* fallbackStrings = nullptr;
		std::string current;
		std::string fallback;
		std::uint64_t generation = 0;
		mutable std::set<std::string, std::less<>> missing;
	};

	// Format's replacement on its own, for text that did not come from a table.
	[[nodiscard]] std::string FormatText(std::string_view pattern, std::initializer_list<std::string_view> args);
} // namespace engine::data
