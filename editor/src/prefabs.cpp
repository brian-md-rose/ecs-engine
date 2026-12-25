#include "editor/prefabs.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <system_error>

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

		std::filesystem::path FileOf(const std::filesystem::path& folder, const std::string& name)
		{
			return folder / (name + ".json");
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
		if (hadInstance)
			registry.TryGetComponent<ecs::PrefabInstance>(root)->name = name;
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
				registry.TryGetComponent<ecs::PrefabInstance>(root)->name = previous;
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
		if (auto* instance = registry.TryGetComponent<ecs::PrefabInstance>(roots.front()))
			instance->name = name;
		else
			registry.Add<ecs::PrefabInstance>(roots.front(), ecs::PrefabInstance{name});
		return roots.front();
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
		ApplyReport& out = report != nullptr ? *report : local;
		std::vector<ecs::Entity> others;
		registry.Each<ecs::PrefabInstance>([&](ecs::Entity entity, const ecs::PrefabInstance& instance)
		{
			if (entity != root && instance.name == name) others.push_back(entity);
		});
		// A nested instance of the same prefab inside root or inside another copy is part of that tree, not a copy to
		// update by itself (the update of its outer tree covers it).
		const auto insideAnother = [&](ecs::Entity entity)
		{
			for (auto up = ParentOfEntity(registry, entity); up; up = ParentOfEntity(registry, *up))
				if (*up == root || std::find(others.begin(), others.end(), *up) != others.end()) return true;
			return false;
		};
		std::erase_if(others, insideAnother);
		for (const ecs::Entity other : others)
		{
			const PrefabSyncResult synced = SyncCopyToPrefab(registry, types, other, *before, *after);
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
			}
			out.keptEdited += synced.keptEdited;
		}
		return true;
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
