#include "editor/entitypanels.hpp"
#include "panelparts.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/locked.hpp"
#include "ecs/name.hpp"
#include "ecs/typeregistry.hpp"
#include "editor/assetdrag.hpp"
#include "editor/entityops.hpp"
#include "graphics/hidden.hpp"

namespace engine::editor
{

	std::shared_ptr<PanelState> AddEntityPanels(Editor& editor, std::function<ecs::World&()> world)
	{
		const auto state = std::make_shared<PanelState>();
		editor.AddPanel("Hierarchy", [world, state]
		{
			detail::DrawHierarchy(world(), *state);
		});
		editor.AddPanel("Inspector", [world, state]
		{
			detail::DrawInspector(world(), *state);
		});
		editor.SetPanelDock("Hierarchy", Editor::DockArea::Left);
		editor.SetPanelDock("Inspector", Editor::DockArea::Right);
		editor.SetPanelOpen("Hierarchy", true);
		editor.SetPanelOpen("Inspector", true);
		return state;
	}

	std::shared_ptr<PanelState> AddEntityPanels(Editor& editor, ecs::World& world)
	{
		return AddEntityPanels(editor, [&world]() -> ecs::World&
		{
			return world;
		});
	}

	std::vector<ecs::Entity> PanelState::All() const
	{
		std::vector<ecs::Entity> all;
		if (!selected.IsNull()) all.push_back(selected);
		for (const ecs::Entity entity : extra)
			if (entity != selected) all.push_back(entity);
		return all;
	}

	bool PanelState::IsSelected(ecs::Entity entity) const
	{
		if (entity.IsNull()) return false;
		return entity == selected || std::find(extra.begin(), extra.end(), entity) != extra.end();
	}

	void PanelState::Select(ecs::Entity entity)
	{
		selected = entity;
		extra.clear();
	}

	void PanelState::Toggle(ecs::Entity entity)
	{
		if (entity.IsNull()) return;
		std::vector<ecs::Entity> all = All();
		const auto found = std::find(all.begin(), all.end(), entity);
		if (found != all.end())
			all.erase(found);
		else
			all.insert(all.begin(), entity);
		selected = all.empty() ? ecs::Entity::Null : all.front();
		extra.assign(all.empty() ? all.end() : all.begin() + 1, all.end());
	}

	void PanelState::Prune(const ecs::Registry& registry)
	{
		std::vector<ecs::Entity> all = All();
		all.erase(std::remove_if(all.begin(), all.end(),
		                         [&registry](ecs::Entity entity)
		{
			return !registry.IsAlive(entity);
		}),
		          all.end());
		selected = all.empty() ? ecs::Entity::Null : all.front();
		extra.assign(all.empty() ? all.end() : all.begin() + 1, all.end());
	}

	namespace
	{
		// True if some other entity of the selection is an ancestor of entity.
		bool HasSelectedAncestor(const ecs::Registry& registry, const PanelState& state, ecs::Entity entity)
		{
			ecs::Entity at = entity;
			for (int depth = 0; depth < 256; ++depth)
			{
				const auto* parent = registry.TryGetComponent<ecs::Parent>(at);
				if (parent == nullptr || parent->entity.IsNull()) return false;
				if (state.IsSelected(parent->entity)) return true;
				at = parent->entity;
			}
			return false;
		}
	} // namespace

	std::vector<ecs::Entity> SelectionRoots(const ecs::Registry& registry, const PanelState& state)
	{
		std::vector<ecs::Entity> roots;
		for (const ecs::Entity entity : state.All())
			if (registry.IsAlive(entity) && !HasSelectedAncestor(registry, state, entity)) roots.push_back(entity);
		return roots;
	}

	bool FieldIsMixed(const ecs::Registry& registry, const ecs::TypeInfo& type, const ecs::FieldInfo& field,
	                  const std::vector<ecs::Entity>& entities, const ecs::IEntityIds& ids)
	{
		std::optional<core::JsonValue> first;
		for (const ecs::Entity entity : entities)
		{
			if (!registry.IsAlive(entity) || !type.Has(registry, entity)) continue;
			core::JsonValue value;
			std::string error;
			if (!field.save(type.Get(registry, entity), ids, value, error)) continue;
			if (!first)
				first = std::move(value);
			else if (!(*first == value))
				return true;
		}
		return false;
	}

	std::size_t SetFieldOnEntities(ecs::Registry& registry, const ecs::TypeInfo& type, const ecs::FieldInfo& field,
	                               const core::JsonValue& value, const std::vector<ecs::Entity>& entities,
	                               const ecs::IEntityIds& ids, std::string& error)
	{
		error.clear();
		const bool isParent = type.Type() == std::type_index(typeid(ecs::Parent));
		std::size_t changed = 0;
		for (const ecs::Entity entity : entities)
		{
			if (!registry.IsAlive(entity) || !type.Has(registry, entity)) continue;
			std::string problem;
			// A new parent must not make a loop, which would hang anything that walks up the hierarchy.
			if (isParent)
			{
				const auto parentId = value.AsInt();
				const auto parentEntity = parentId ? ids.EntityOf(*parentId) : std::nullopt;
				if (parentEntity && WouldMakeLoop(registry, entity, *parentEntity))
				{
					problem = "can't parent " + LabelOf(registry, entity) + " to itself or something under it";
				}
			}
			if (problem.empty() && !field.load(type.Get(registry, entity), value, ids, problem))
				problem = type.Name() + "." + field.name + ": " + problem;
			if (problem.empty())
				++changed;
			else if (error.empty())
				error = problem;
		}
		return changed;
	}

	void DeleteSelection(ecs::Registry& registry, PanelState& state)
	{
		for (const ecs::Entity entity : state.All())
			if (registry.IsAlive(entity)) DestroyTree(registry, entity);
		state.Select(ecs::Entity::Null);
	}

	void DuplicateSelection(ecs::Registry& registry, const ecs::TypeRegistry& types, PanelState& state)
	{
		std::vector<ecs::Entity> copies;
		for (const ecs::Entity entity : SelectionRoots(registry, state))
		{
			ecs::Issues issues;
			const ecs::Entity copy = DuplicateTree(registry, types, entity, issues);
			if (!copy.IsNull())
				copies.push_back(copy);
			else if (!issues.errors.empty())
				state.status = "can't duplicate: " + issues.errors.front().path + ": " + issues.errors.front().message;
		}
		if (copies.empty()) return;
		state.Select(copies.front());
		state.extra.assign(copies.begin() + 1, copies.end());
	}
} // namespace engine::editor
