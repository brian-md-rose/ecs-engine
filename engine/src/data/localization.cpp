#include "data/localization.hpp"

#include <algorithm>

#include "core/assetsource.hpp"
#include "core/json.hpp"
#include "core/utf8.hpp"

namespace engine::data
{
	namespace
	{
		std::string KeyPath(std::string_view language, std::string_view key)
		{
			std::string path(language);
			path += '.';
			path += key;
			return path;
		}

		std::string FallbackMessage(std::string_view fallbackId)
		{
			std::string message = "key not in the fallback language (";
			message += fallbackId;
			message += ')';
			return message;
		}

		bool ValidUtf8(std::string_view text)
		{
			while (!text.empty())
			{
				const core::DecodedCharacter decoded = core::DecodeUtf8(text);
				// A real U+FFFD is three bytes; an invalid byte decodes to it using one.
				if (decoded.codePoint == core::kReplacementCharacter && decoded.length != 3) return false;
				text.remove_prefix(decoded.length);
			}
			return true;
		}
	} // namespace

	std::string FormatText(std::string_view pattern, std::initializer_list<std::string_view> args)
	{
		std::string out;
		out.reserve(pattern.size());
		for (std::size_t i = 0; i < pattern.size(); ++i)
		{
			const char c = pattern[i];
			if ((c == '{' || c == '}') && i + 1 < pattern.size() && pattern[i + 1] == c)
			{
				out += c;
				++i;
			}
			else if (c == '{')
			{
				std::size_t end = i + 1;
				std::size_t number = 0;
				while (end < pattern.size() && pattern[end] >= '0' && pattern[end] <= '9' && end - i < 6)
				{
					number = number * 10 + static_cast<std::size_t>(pattern[end] - '0');
					++end;
				}
				if (end > i + 1 && end < pattern.size() && pattern[end] == '}' && number < args.size())
				{
					out += *(args.begin() + static_cast<std::ptrdiff_t>(number));
					i = end;
				}
				else
				{
					out += c;
				}
			}
			else
			{
				out += c;
			}
		}
		return out;
	}

	bool Localization::Load(const std::filesystem::path& folder, ecs::Issues& issues)
	{
		std::string error;
		const auto files = core::Assets().ListFiles(folder, error);
		if (!files)
		{
			issues.errors.push_back({core::PathText(folder), "cannot list the text folder: " + error});
			return false;
		}
		const std::size_t errorsBefore = issues.errors.size();
		std::unordered_map<std::string, Strings, Hash, std::equal_to<>> loaded;
		for (const std::filesystem::path& file : *files)
		{
			if (file.extension() != ".json") continue;
			const std::string id = file.stem().string();
			const core::JsonResult parsed = core::LoadAssetJson(file);
			if (!parsed.value)
			{
				issues.errors.push_back({id, core::FormatError(core::PathText(file), parsed.error)});
				continue;
			}
			const core::JsonValue& doc = *parsed.value;
			if (!doc.IsObject())
			{
				issues.errors.push_back({id, "expected an object"});
				continue;
			}
			Strings strings;
			strings.name = id;
			for (const auto& [key, value] : *doc.AsObject())
			{
				if (key == "name")
				{
					if (const auto name = value.AsString()) strings.name = std::string(*name);
					else issues.errors.push_back({id + ".name", "expected a string"});
				}
				else if (key != "strings")
				{
					issues.warnings.push_back({KeyPath(id, key), "unknown key, ignored"});
				}
			}
			const core::JsonValue* table = doc.Find("strings");
			if (table == nullptr || !table->IsObject())
			{
				issues.errors.push_back({id, "needs a \"strings\" object"});
				continue;
			}
			for (const auto& [key, value] : *table->AsObject())
			{
				const std::string path = KeyPath(id, key);
				const auto text = value.AsString();
				if (key.empty()) issues.errors.push_back({id, "a string has an empty key"});
				else if (!text) issues.errors.push_back({path, "expected a string"});
				else if (!ValidUtf8(*text)) issues.errors.push_back({path, "text is not valid UTF-8"});
				else strings.byKey[key] = std::string(*text);
			}
			loaded.emplace(id, std::move(strings));
		}
		if (issues.errors.size() != errorsBefore) return false;
		if (loaded.empty())
		{
			issues.errors.push_back({core::PathText(folder), "no language files (<id>.json) found"});
			return false;
		}

		std::string newFallback = fallback;
		if (!loaded.contains(newFallback))
		{
			newFallback = loaded.contains("en") ? "en" : std::string();
			if (newFallback.empty())
			{
				newFallback = std::min_element(loaded.begin(), loaded.end(), [](const auto& a, const auto& b)
				                               { return a.first < b.first; })->first;
			}
		}
		const Strings& base = loaded.find(newFallback)->second;
		for (const auto& [id, strings] : loaded)
		{
			if (id == newFallback) continue;
			for (const auto& [key, text] : base.byKey)
			{
				if (!strings.byKey.contains(key)) issues.warnings.push_back({KeyPath(id, key), "no translation"});
			}
			for (const auto& [key, text] : strings.byKey)
			{
				if (!base.byKey.contains(key))
					issues.warnings.push_back({KeyPath(id, key), FallbackMessage(newFallback)});
			}
		}

		languages = std::move(loaded);
		fallback = newFallback;
		if (!languages.contains(current)) current = fallback;
		Refresh();
		missing.clear();
		++generation;
		return true;
	}

	std::vector<std::string> Localization::Languages() const
	{
		std::vector<std::string> ids;
		ids.reserve(languages.size());
		for (const auto& entry : languages)
			ids.push_back(entry.first);
		std::sort(ids.begin(), ids.end());
		return ids;
	}

	std::string_view Localization::DisplayName(std::string_view id) const
	{
		const auto found = languages.find(id);
		return found == languages.end() ? id : std::string_view(found->second.name);
	}

	bool Localization::HasLanguage(std::string_view id) const
	{
		return languages.contains(id);
	}

	bool Localization::SetLanguage(std::string_view id)
	{
		if (!languages.contains(id)) return false;
		if (current != id)
		{
			current = std::string(id);
			Refresh();
			++generation;
		}
		return true;
	}

	bool Localization::SetFallback(std::string_view id)
	{
		if (!languages.contains(id)) return false;
		if (fallback != id)
		{
			fallback = std::string(id);
			Refresh();
			++generation;
		}
		return true;
	}

	const std::string* Localization::Lookup(const Strings* language, std::string_view key) const
	{
		if (language == nullptr) return nullptr;
		const auto found = language->byKey.find(key);
		return found == language->byKey.end() ? nullptr : &found->second;
	}

	Localization& Localization::operator=(const Localization& other)
	{
		if (this == &other) return *this;
		languages = other.languages;
		current = other.current;
		fallback = other.fallback;
		generation = other.generation;
		missing = other.missing;
		Refresh();
		return *this;
	}

	Localization& Localization::operator=(Localization&& other) noexcept
	{
		if (this == &other) return *this;
		languages = std::move(other.languages);
		current = std::move(other.current);
		fallback = std::move(other.fallback);
		generation = other.generation;
		missing = std::move(other.missing);
		other.languages.clear();
		other.current.clear();
		other.fallback.clear();
		other.missing.clear();
		other.Refresh();
		Refresh();
		return *this;
	}

	void Localization::Refresh()
	{
		const auto cur = languages.find(current);
		currentStrings = cur == languages.end() ? nullptr : &cur->second;
		const auto fb = languages.find(fallback);
		fallbackStrings = fb == languages.end() ? nullptr : &fb->second;
	}

	bool Localization::Has(std::string_view key) const
	{
		return Lookup(currentStrings, key) != nullptr || Lookup(fallbackStrings, key) != nullptr;
	}

	std::string_view Localization::Text(std::string_view key) const
	{
		if (const std::string* text = Lookup(currentStrings, key)) return *text;
		if (const std::string* text = Lookup(fallbackStrings, key)) return *text;
		if (!missing.contains(key)) missing.emplace(key);
		return key;
	}

	std::string Localization::Format(std::string_view key, std::initializer_list<std::string_view> args) const
	{
		return FormatText(Text(key), args);
	}
} // namespace engine::data
