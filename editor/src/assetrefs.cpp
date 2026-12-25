#include "editor/assetrefs.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <system_error>

#include "core/json.hpp"
#include "core/text.hpp"
#include "editor/assetcatalog.hpp"
#include "editor/prefabs.hpp"
#include "graphics/sheetmanifest.hpp"

namespace engine::editor
{
	namespace
	{
		// Calls visit(entity, component, field, value) for each field of each component of each entity of a scene or
		// prefab document, where wanted(component, field) says so. visit may change the value.
		using Wanted = std::function<bool(const std::string& component, const std::string& field)>;
		using Visit = std::function<void(const std::string& entity, const std::string& component,
		                                 const std::string& field, core::JsonValue& value)>;

		std::string EntityLabel(const core::JsonValue& entity, std::size_t index)
		{
			if (const core::JsonValue* name = entity.Find("name"); name != nullptr && name->AsString() &&
			                                                       !name->AsString()->empty())
				return std::string(*name->AsString());
			const core::JsonValue* id = entity.Find("id");
			return "#" + std::to_string(id != nullptr && id->AsInt() ? *id->AsInt() : static_cast<std::int64_t>(index));
		}

		// Copied, so a visit that replaces a value does not run into the loop over the members.
		std::vector<std::string> KeysOf(const core::JsonValue& object)
		{
			std::vector<std::string> keys;
			if (const core::JsonObject* members = object.AsObject())
				for (const auto& member : *members)
					keys.push_back(member.first);
			return keys;
		}

		void Walk(core::JsonValue& document, const Wanted& wanted, const Visit& visit)
		{
			core::JsonValue* entities = document.Find("entities");
			if (entities == nullptr || !entities->IsArray()) return;
			for (std::size_t i = 0; i < entities->Size(); ++i)
			{
				core::JsonValue& entity = (*entities)[i];
				const std::string label = EntityLabel(entity, i);
				core::JsonValue* components = entity.Find("components");
				if (components == nullptr || !components->IsObject()) continue;
				for (const std::string& componentName : KeysOf(*components))
				{
					core::JsonValue* body = components->Find(componentName);
					if (body == nullptr || !body->IsObject()) continue;
					for (const std::string& fieldName : KeysOf(*body))
					{
						if (!wanted(componentName, fieldName)) continue;
						core::JsonValue* value = body->Find(fieldName);
						if (value != nullptr) visit(label, componentName, fieldName, *value);
					}
				}
			}
		}

		// The (component, field) pairs that name an asset of this kind.
		Wanted AssetFields(const ecs::TypeRegistry& types, ecs::AssetKind kind)
		{
			std::vector<std::pair<std::string, std::string>> pairs;
			for (std::size_t i = 0; i < types.Count(); ++i)
			{
				const ecs::TypeInfo& type = types.At(i);
				for (const ecs::FieldInfo& field : type.Fields())
					if (field.kind == ecs::FieldKind::String && field.hints.assetKind == kind)
						pairs.emplace_back(type.Name(), field.name);
			}
			return [pairs = std::move(pairs)](const std::string& component, const std::string& field)
			{
				return std::find(pairs.begin(), pairs.end(), std::make_pair(component, field)) != pairs.end();
			};
		}

		Wanted PrefabFields()
		{
			return [](const std::string& component, const std::string& field)
			{
				return component == "PrefabInstance" && field == "name";
			};
		}

		std::vector<AssetReference> Find(const std::vector<std::filesystem::path>& files, const Wanted& wanted,
		                                 const std::string& name)
		{
			std::vector<AssetReference> found;
			for (const std::filesystem::path& file : files)
			{
				core::JsonResult loaded = core::LoadJson(file);
				if (!loaded.value) continue;
				Walk(*loaded.value, wanted,
				     [&](const std::string& entity, const std::string& component, const std::string& field,
				         core::JsonValue& value)
				     {
					     if (value.AsString() && *value.AsString() == name)
						     found.push_back({file, entity, component, field});
				     });
			}
			return found;
		}

		RenameOutcome Rewrite(const std::vector<std::filesystem::path>& files, const Wanted& wanted,
		                      const std::string& oldName, const std::string& newName)
		{
			RenameOutcome outcome;
			for (const std::filesystem::path& file : files)
			{
				core::JsonResult loaded = core::LoadJson(file);
				if (!loaded.value)
				{
					++outcome.skipped;
					continue;
				}
				std::size_t count = 0;
				Walk(*loaded.value, wanted,
				     [&](const std::string&, const std::string&, const std::string&, core::JsonValue& value)
				     {
					     if (value.AsString() && *value.AsString() == oldName)
					     {
						     value = core::JsonValue(newName);
						     ++count;
					     }
				     });
				if (count == 0) continue;
				if (!core::WriteJson(file, *loaded.value))
				{
					outcome.error = "can't write " + core::PathText(file);
					return outcome;
				}
				++outcome.filesChanged;
				outcome.replaced += count;
			}
			return outcome;
		}

		bool OneWord(const std::string& name)
		{
			return !name.empty() && std::none_of(name.begin(), name.end(), [](char c)
			{
				return static_cast<unsigned char>(c) <= 0x20 || c == '#';
			});
		}
	} // namespace

	std::vector<std::filesystem::path> ListJsonFiles(const std::vector<std::filesystem::path>& folders)
	{
		std::vector<std::filesystem::path> files;
		for (const std::filesystem::path& folder : folders)
		{
			std::error_code error;
			for (const auto& entry : std::filesystem::directory_iterator(folder, error))
				if (entry.is_regular_file() && entry.path().extension() == ".json") files.push_back(entry.path());
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	std::vector<AssetReference> FindAssetReferences(const ecs::TypeRegistry& types,
	                                                const std::vector<std::filesystem::path>& files,
	                                                ecs::AssetKind kind, const std::string& name)
	{
		return Find(files, AssetFields(types, kind), name);
	}

	std::vector<AssetReference> FindPrefabReferences(const std::vector<std::filesystem::path>& files,
	                                                 const std::string& name)
	{
		return Find(files, PrefabFields(), name);
	}

	RenameOutcome RenameAssetReferences(const ecs::TypeRegistry& types, const std::vector<std::filesystem::path>& files,
	                                    ecs::AssetKind kind, const std::string& oldName, const std::string& newName)
	{
		return Rewrite(files, AssetFields(types, kind), oldName, newName);
	}

	RenameOutcome RenamePrefabReferences(const std::vector<std::filesystem::path>& files, const std::string& oldName,
	                                     const std::string& newName)
	{
		return Rewrite(files, PrefabFields(), oldName, newName);
	}

	std::string RenameSpriteSource(const std::filesystem::path& manifest, std::size_t line, const std::string& oldName,
	                               const std::string& newName)
	{
		if (!OneWord(newName)) return "a sprite name is one word, with no spaces or #";
		if (newName == oldName) return "that is the name it has";
		const auto text = core::ReadTextFile(manifest);
		if (!text) return "can't read " + core::PathText(manifest);

		std::size_t begin = 0;
		for (std::size_t i = 1; i < line; ++i)
		{
			begin = text->find('\n', begin);
			if (begin == std::string::npos) return "line " + std::to_string(line) + " is gone; Rescan";
			++begin;
		}
		std::size_t end = text->find('\n', begin);
		if (end == std::string::npos) end = text->size();
		const std::string_view row = std::string_view(*text).substr(begin, end - begin);
		const std::vector<core::Word> words = core::SplitWords(row);
		if (words.size() < 2 || (words[0].text != "sprite" && words[0].text != "region") || words[1].text != oldName)
			return "line " + std::to_string(line) + " is not '" + oldName + "' any more; Rescan";

		std::string edited = text->substr(0, begin);
		edited += std::string(row.substr(0, words[1].column - 1));
		edited += newName;
		edited += std::string(row.substr(words[1].column - 1 + words[1].text.size()));
		edited += text->substr(end);

		const graphics::PixelSheetResult check = graphics::ParseSheetManifest(edited, manifest.parent_path());
		if (!check.sheet) return "line " + std::to_string(check.error.line) + ": " + check.error.message;

		std::filesystem::path temp = manifest;
		temp += ".tmp";
		{
			std::ofstream out(temp, std::ios::binary | std::ios::trunc);
			out << edited;
			out.close();
			if (!out) return "can't write " + core::PathText(temp);
		}
		std::error_code error;
		std::filesystem::rename(temp, manifest, error);
		if (error)
		{
			std::filesystem::remove(temp, error);
			return "can't replace " + core::PathText(manifest);
		}
		return {};
	}

	std::string RenameSoundFile(const std::filesystem::path& assetsFolder, const std::string& oldName,
	                            const std::string& newName)
	{
		if (newName.empty() || newName.find("..") != std::string::npos || newName.find('\\') != std::string::npos ||
		    newName.front() == '/' || newName.back() == '/' || newName.find("//") != std::string::npos ||
		    newName.find(':') != std::string::npos)
			return "not a path inside the assets folder: " + newName;
		const std::filesystem::path from = assetsFolder / oldName;
		const std::filesystem::path to = assetsFolder / newName;
		if (from.extension() != to.extension()) return "keep the extension " + from.extension().string();
		std::error_code error;
		if (!std::filesystem::exists(from, error)) return "can't find " + oldName + "; Rescan";
		// A name that differs only in case is the same file on Windows: that is a rename, not a clash.
		if (std::filesystem::exists(to, error) && !(newName != oldName && std::filesystem::equivalent(from, to, error)))
			return newName + " already exists";
		if (!std::filesystem::is_directory(to.parent_path(), error)) return "there is no folder " + to.parent_path().string();
		std::filesystem::rename(from, to, error);
		if (error) return "can't rename the file: " + error.message();
		return {};
	}

	std::string RenamePrefabFile(const std::filesystem::path& prefabFolder, const std::string& oldName,
	                             const std::string& newName)
	{
		if (!IsValidPrefabName(newName)) return "not a usable prefab name: " + newName;
		if (newName == oldName) return "that is the name it has";
		const std::filesystem::path from = prefabFolder / (oldName + ".json");
		const std::filesystem::path to = prefabFolder / (newName + ".json");
		std::error_code error;
		if (!std::filesystem::exists(from, error)) return "can't find the prefab " + oldName;
		if (std::filesystem::exists(to, error)) return "there is already a prefab called " + newName;
		std::filesystem::rename(from, to, error);
		if (error) return "can't rename the file: " + error.message();
		// The kept versions go with it, so copies of the prefab can still be updated. Best effort.
		const std::filesystem::path history = prefabFolder / ".history";
		const std::string prefix = oldName + ".";
		std::vector<std::filesystem::path> versions;
		for (std::filesystem::directory_iterator it(history, error), end; !error && it != end; it.increment(error))
		{
			const std::filesystem::path& entryPath = it->path();
			const std::string file = entryPath.filename().string();
			// "<name>.<16 hex digits>.json", so a prefab called "door" does not take "door.2.x.json" of another name
			if (file.size() == prefix.size() + 16 + 5 && file.compare(0, prefix.size(), prefix) == 0 &&
			    file.ends_with(".json"))
				versions.push_back(entryPath);
		}
		for (const std::filesystem::path& version : versions)
		{
			const std::string file = version.filename().string();
			std::filesystem::rename(version, history / (newName + file.substr(oldName.size())), error);
		}
		return {};
	}
} // namespace engine::editor
