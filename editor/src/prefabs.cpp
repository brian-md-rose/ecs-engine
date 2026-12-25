#include "editor/prefabs.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string_view>
#include <system_error>

#include "core/log.hpp"
#include "core/text.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/prefabinstance.hpp"
#include "ecs/prefabpart.hpp"
#include "ecs/scene.hpp"
#include "editor/entityops.hpp"
#include "editor/prefabsync.hpp"
#include "editor/viewport.hpp"

namespace engine::editor
{
	namespace
	{
		std::optional<ecs::Entity> ParentOfEntity(const ecs::Registry& registry, ecs::Entity entity)
		{
			if (const auto* link = registry.TryGetComponent<ecs::Parent>(entity))
				if (registry.IsAlive(link->entity)) return link->entity;
			return std::nullopt;
		}

		std::string FirstProblem(const ecs::Issues& issues, const std::string& fallback)
		{
			if (issues.errors.empty()) return fallback;
			const ecs::Issue& issue = issues.errors.front();
			return issue.path.empty() ? issue.message : issue.path + ": " + issue.message;
		}

		// FNV-1a over the text, as 16 hex digits: names a version of a prefab file. Not for security.
		std::string HashOf(std::string_view text)
		{
			std::uint64_t hash = 14695981039346656037ULL;
			for (const char c : text)
			{
				hash ^= static_cast<unsigned char>(c);
				hash *= 1099511628211ULL;
			}
			constexpr std::string_view digits = "0123456789abcdef";
			std::string out(16, '0');
			for (std::size_t i = 0; i < 16; ++i)
				out[15 - i] = digits[(hash >> (4 * i)) & 0xF];
			return out;
		}

		std::filesystem::path SnapshotFile(const std::filesystem::path& folder, const std::string& name,
		                                   const std::string& hash)
		{
			return folder / ".history" / (name + "." + hash + ".json");
		}

		// Keeps text as the version called hash of prefab name, if it is not kept yet. Best effort: a copy whose
		// version is missing is simply not updated later.
		void KeepVersion(const std::filesystem::path& folder, const std::string& name, const std::string& hash,
		                 const std::string& text)
		{
			const std::filesystem::path file = SnapshotFile(folder, name, hash);
			std::error_code fsError;
			if (std::filesystem::exists(file, fsError)) return;
			std::filesystem::create_directories(file.parent_path(), fsError);
			std::ofstream out(file, std::ios::binary | std::ios::trunc);
			out << text;
			out.flush();
			if (!out) core::LogWarning("can't keep this version of prefab " + name + " in " + file.string());
		}

		std::filesystem::path FileOf(const std::filesystem::path& folder, const std::string& name)
		{
			return folder / (name + ".json");
		}

		// Brings every copy of prefab `name` in the registry (except `skip`) up to the prefab's current file. A copy
		// is brought from the version it remembers (its `base`) or, if it remembers none, from fallbackOld (empty: it
		// can't be updated). Copies already on the current version are left alone.
		void SyncCopies(ecs::Registry& registry, const ecs::TypeRegistry& types, const std::filesystem::path& folder,
		                const std::string& name, ecs::Entity skip, const std::string& fallbackOld, ApplyReport& out)
		{
			const std::optional<std::string> current = core::ReadTextFile(FileOf(folder, name));
			if (!current) return;
			const std::string currentHash = HashOf(*current);
			std::vector<ecs::Entity> copies;
			registry.Each<ecs::PrefabInstance>([&](ecs::Entity entity, const ecs::PrefabInstance& instance)
			{
				if (entity != skip && instance.name == name && instance.base != currentHash) copies.push_back(entity);
			});
			// A nested instance inside another copy is part of that tree, not a copy to update by itself.
			const auto insideAnother = [&](ecs::Entity entity)
			{
				for (auto up = ParentOfEntity(registry, entity); up; up = ParentOfEntity(registry, *up))
					if ((!skip.IsNull() && *up == skip) || std::find(copies.begin(), copies.end(), *up) != copies.end())
						return true;
				return false;
			};
			std::erase_if(copies, insideAnother);
			for (const ecs::Entity copy : copies)
			{
				const std::string base = registry.GetComponent<ecs::PrefabInstance>(copy).base;
				std::string oldText = fallbackOld;
				if (!base.empty())
				{
					auto kept = core::ReadTextFile(SnapshotFile(folder, name, base));
					if (!kept && !fallbackOld.empty() && base == HashOf(fallbackOld)) kept = fallbackOld;
					if (!kept)
					{
						++out.skipped;
						if (out.firstProblem.empty())
							out.firstProblem = "an earlier version of " + name + " is not kept; use Revert to prefab";
						continue;
					}
					oldText = *kept;
				}
				if (oldText.empty())
				{
					++out.skipped;
					if (out.firstProblem.empty())
						out.firstProblem =
						    "a copy of " + name + " does not know which version it is; use Revert to prefab";
					continue;
				}
				const PrefabSyncResult synced = SyncCopyToPrefab(registry, types, copy, oldText, *current);
				out.keptEdited += synced.keptEdited;
				if (synced.ok)
				{
					++out.updated;
				}
				else
				{
					// A copy that was changed before a component failed to load is half updated: counted, and reported.
					std::string& first = synced.changed ? out.firstPartialProblem : out.firstProblem;
					++(synced.changed ? out.partial : out.skipped);
					if (first.empty()) first = synced.error;
					if (!synced.changed) continue;
				}
				registry.GetComponent<ecs::PrefabInstance>(copy).base = currentHash;
			}
		}
	} // namespace

	std::filesystem::path PrefabFolder(const std::filesystem::path& assetsFolder)
	{
		return assetsFolder / "prefabs";
	}

	bool IsValidPrefabName(const std::string& name)
	{
		// What Windows allows in a file name: no folders, dots, wildcards or quotes, no control characters, and no
		// space at the end.
		if (name.empty() || name.back() == ' ') return false;
		if (name.find_first_of("/\\:.*?\"<>|") != std::string::npos) return false;
		return std::none_of(name.begin(), name.end(), [](char c)
		{
			return static_cast<unsigned char>(c) < 0x20;
		});
	}

	std::vector<std::string> ListPrefabs(const std::filesystem::path& folder)
	{
		std::vector<std::string> names;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(folder, error))
			if (entry.is_regular_file() && entry.path().extension() == ".json")
				names.push_back(entry.path().stem().string());
		std::sort(names.begin(), names.end());
		return names;
	}

	bool SavePrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                const std::filesystem::path& folder, const std::string& name, std::string& error)
	{
		if (!IsValidPrefabName(name))
		{
			error = "a prefab name can't be empty, end in a space, or have dots, slashes, colons or other characters a "
			        "file name can't hold";
			return false;
		}
		if (!registry.IsAlive(root))
		{
			error = "the entity no longer exists";
			return false;
		}
		// The file records where it came from, so a copy made from it knows too. Put back if saving fails.
		const bool hadInstance = registry.HasComponent<ecs::PrefabInstance>(root);
		const std::string previous = hadInstance ? registry.TryGetComponent<ecs::PrefabInstance>(root)->name : "";
		const std::string previousBase = hadInstance ? registry.TryGetComponent<ecs::PrefabInstance>(root)->base : "";
		if (hadInstance)
		{
			// The file must not hold its own version, which is a hash of the file.
			registry.TryGetComponent<ecs::PrefabInstance>(root)->name = name;
			registry.TryGetComponent<ecs::PrefabInstance>(root)->base.clear();
		}
		else
			registry.Add<ecs::PrefabInstance>(root, ecs::PrefabInstance{name});
		// Every entity of the tree gets a PrefabPart, so copies can be matched to it later.
		const std::vector<ecs::Entity> numbered = AssignPrefabParts(registry, root);
		const auto undo = [&]
		{
			// Also drops a number that was only changed because it repeated; a tree that repeats numbers is broken
			// anyway.
			for (const ecs::Entity entity : numbered)
				registry.Remove<ecs::PrefabPart>(entity);
			if (hadInstance)
			{
				registry.TryGetComponent<ecs::PrefabInstance>(root)->name = previous;
				registry.TryGetComponent<ecs::PrefabInstance>(root)->base = previousBase;
			}
			else
				registry.Remove<ecs::PrefabInstance>(root);
		};

		ecs::Issues issues;
		const std::array<ecs::Entity, 1> roots{{root}};
		const std::string text = CopyTrees(registry, types, roots, issues);
		if (text.empty())
		{
			undo();
			error = FirstProblem(issues, "nothing to save");
			return false;
		}
		std::error_code fsError;
		std::filesystem::create_directories(folder, fsError);
		// Written beside the file and renamed over it, so a failed write leaves the old prefab as it was.
		const std::filesystem::path file = FileOf(folder, name);
		std::filesystem::path temporary = file;
		temporary += ".tmp";
		{
			std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
			out << text;
			out.flush();
			if (!out)
			{
				undo();
				std::filesystem::remove(temporary, fsError);
				error = "can't write " + file.string();
				return false;
			}
		}
		std::filesystem::rename(temporary, file, fsError);
		if (fsError)
		{
			undo();
			std::filesystem::remove(temporary, fsError);
			error = "can't write " + file.string();
			return false;
		}
		// This root is now exactly the new version; its other copies learn it when they are updated.
		const std::string version = HashOf(text);
		KeepVersion(folder, name, version, text);
		registry.TryGetComponent<ecs::PrefabInstance>(root)->base = version;
		return true;
	}

	ecs::Entity InstantiatePrefab(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                              const std::filesystem::path& folder, const std::string& name, std::string& error)
	{
		if (!IsValidPrefabName(name))
		{
			error = "not a prefab name: " + name;
			return ecs::Entity::Null;
		}
		const std::optional<std::string> text = core::ReadTextFile(FileOf(folder, name));
		if (!text)
		{
			error = "no prefab file " + FileOf(folder, name).string();
			return ecs::Entity::Null;
		}
		ecs::Issues issues;
		const std::vector<ecs::Entity> roots = PasteTrees(registry, types, *text, issues);
		if (roots.empty())
		{
			error = FirstProblem(issues, "the prefab holds no entities");
			return ecs::Entity::Null;
		}
		if (roots.size() != 1)
		{
			// Not a tree: put it back as it was.
			for (const ecs::Entity extra : roots)
				DestroyTree(registry, extra);
			error = "a prefab must have exactly one root entity, " + name + " has " + std::to_string(roots.size());
			return ecs::Entity::Null;
		}
		// Whatever the file says, the copy knows its prefab by the file's name.
		const std::string version = HashOf(*text);
		KeepVersion(folder, name, version, *text);
		if (auto* instance = registry.TryGetComponent<ecs::PrefabInstance>(roots.front()))
		{
			instance->name = name;
			instance->base = version;
		}
		else
		{
			registry.Add<ecs::PrefabInstance>(roots.front(), ecs::PrefabInstance{name, version});
		}
		return roots.front();
	}

	std::filesystem::path PrefabVersionFile(const std::filesystem::path& folder, const std::string& name,
	                                        const std::string& hash)
	{
		return SnapshotFile(folder, name, hash);
	}

	std::string PrefabNameOf(const ecs::Registry& registry, ecs::Entity root)
	{
		if (!registry.IsAlive(root)) return {};
		const auto* instance = registry.TryGetComponent<ecs::PrefabInstance>(root);
		return instance == nullptr ? std::string{} : instance->name;
	}

	bool ApplyToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                   const std::filesystem::path& folder, std::string& error, ApplyReport* report)
	{
		const std::string name = PrefabNameOf(registry, root);
		if (name.empty())
		{
			error = "this entity is not an instance of a prefab";
			return false;
		}
		// The file as it is now, which the other copies were last made from or updated to.
		const std::optional<std::string> before = core::ReadTextFile(FileOf(folder, name));
		if (!SavePrefab(registry, types, root, folder, name, error)) return false;
		const std::optional<std::string> after = core::ReadTextFile(FileOf(folder, name));
		if (!before || !after || *before == *after) return true;

		ApplyReport local;
		SyncCopies(registry, types, folder, name, root, *before, report != nullptr ? *report : local);
		return true;
	}

	void UpdateStaleCopies(ecs::Registry& registry, const ecs::TypeRegistry& types, const std::filesystem::path& folder,
	                       ApplyReport& report)
	{
		std::vector<std::string> names;
		registry.Each<ecs::PrefabInstance>([&](ecs::Entity, const ecs::PrefabInstance& instance)
		{
			if (!instance.name.empty() && std::find(names.begin(), names.end(), instance.name) == names.end())
				names.push_back(instance.name);
		});
		for (const std::string& name : names)
			SyncCopies(registry, types, folder, name, ecs::Entity::Null, {}, report);
	}

	std::vector<SceneFileUpdate> UpdateCopiesInSceneFiles(const ecs::TypeRegistry& types,
	                                                      const std::filesystem::path& scenesFolder,
	                                                      const std::filesystem::path& prefabsFolder,
	                                                      const std::string& exceptScene, bool write)
	{
		std::vector<std::string> files;
		std::error_code fsError;
		for (std::filesystem::directory_iterator it(scenesFolder, fsError), end; !fsError && it != end;
		     it.increment(fsError))
		{
			std::error_code entryError;
			if (it->is_regular_file(entryError) && it->path().extension() == ".json" &&
			    it->path().filename().string() != exceptScene)
				files.push_back(it->path().filename().string());
		}
		std::sort(files.begin(), files.end());

		std::vector<SceneFileUpdate> result;
		for (const std::string& file : files)
		{
			ecs::Registry scratch;
			ecs::SceneSettings settings;
			const ecs::SceneLoadResult loaded = ecs::LoadSceneFile(scratch, types, scenesFolder / file, &settings);
			if (!loaded.Ok()) continue; // not a scene (or not one this editor can read): nothing to say about it
			// A warning means something in the file did not load (a component that is not registered, say), and a
			// save would lose it: such a scene is only listed, never written.
			const bool lossy = !loaded.issues.warnings.empty();
			ApplyReport report;
			UpdateStaleCopies(scratch, types, prefabsFolder, report);
			if (report.updated + report.partial + report.skipped == 0) continue;
			SceneFileUpdate update{file, report.updated, report.skipped, report.partial,
			                       report.partial > 0 ? report.firstPartialProblem : report.firstProblem};
			if (lossy && report.updated + report.partial > 0)
			{
				update.problem = "not changed: it has parts this editor does not know, open it and update there";
				update.skipped += update.updated + update.partial;
				update.updated = update.partial = 0;
			}
			else if (write && report.updated + report.partial > 0)
			{
				// Written beside the file and renamed over it, so a failed write leaves the scene as it was.
				ecs::Issues issues;
				const std::filesystem::path target = scenesFolder / file;
				std::filesystem::path temporary = target;
				temporary += ".tmp";
				std::error_code renameError;
				if (!ecs::SaveSceneFile(scratch, types, temporary, issues, &settings) ||
				    (std::filesystem::rename(temporary, target, renameError), renameError))
				{
					std::filesystem::remove(temporary, renameError);
					update.problem = "can't save " + file;
					update.saveFailed = true;
				}
			}
			result.push_back(std::move(update));
		}
		return result;
	}

	ecs::Entity RevertToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                           const std::filesystem::path& folder, std::string& error)
	{
		const std::string name = PrefabNameOf(registry, root);
		if (name.empty())
		{
			error = "this entity is not an instance of a prefab";
			return ecs::Entity::Null;
		}
		// The new copy first, so a prefab that can't be loaded leaves the scene as it was.
		const ecs::Entity fresh = InstantiatePrefab(registry, types, folder, name, error);
		if (fresh.IsNull()) return ecs::Entity::Null;
		ecs::Entity parent = ecs::Entity::Null;
		if (const auto* link = registry.TryGetComponent<ecs::Parent>(root)) parent = link->entity;
		const std::optional<graphics::Position> at = MovablePosition(registry, root);
		// Into place before the old tree goes, so a copy that can't go there leaves the scene as it was.
		if (!parent.IsNull() && registry.IsAlive(parent) && !SetParent(registry, fresh, parent))
		{
			DestroyTree(registry, fresh);
			error = "can't put the copy under its parent";
			return ecs::Entity::Null;
		}
		if (at) (void)SetMovablePosition(registry, fresh, *at);
		DestroyTree(registry, root);
		return fresh;
	}
} // namespace engine::editor
