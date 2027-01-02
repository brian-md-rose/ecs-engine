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
	namespace
	{
		using core::JsonArray;
		using core::JsonValue;
		using ecs::Entity;
		using ecs::FieldInfo;
		using ecs::FieldKind;
		using ecs::Registry;
		using ecs::TypeInfo;
		using ecs::TypeRegistry;

		constexpr const char* kDragPayload = "ecs-entity";

		// What the hierarchy was asked to do while it was drawing; done once the tree is finished, since drawing
		// walks the entities it would change.
		struct Pending
		{
			enum class Kind
			{
				None,
				AddChild,
				Duplicate,
				Delete,
				Reparent,
				Command
			};
			Kind kind = Kind::None;
			Entity target = Entity::Null;
			Entity newParent = Entity::Null;
			std::size_t command = 0; // Command: an index into PanelState::entityCommands
		};

		// Adds or removes a tag on the entity, and on the whole selection when the entity is part of it, so one click on
		// a selected row hides or locks them all. The new state follows the clicked entity's.
		template <typename Tag>
		void ToggleTag(Registry& registry, const PanelState& state, Entity entity)
		{
			const bool add = !registry.HasComponent<Tag>(entity);
			std::vector<Entity> targets{entity};
			if (state.IsSelected(entity)) targets = state.All();
			for (const Entity target : targets)
			{
				if (!registry.IsAlive(target)) continue;
				if (add && !registry.HasComponent<Tag>(target))
					registry.Add<Tag>(target, Tag{});
				else if (!add && registry.HasComponent<Tag>(target))
					registry.Remove<Tag>(target);
			}
		}

		void DrawNode(Registry& registry, const Tree& tree, PanelState& state, Pending& pending, Entity entity,
		              std::vector<Entity>& path)
		{
			if (!SubtreeMatches(registry, tree, entity, state.filter)) return;
			const auto found = tree.children.find(entity);
			const bool hasChildren = found != tree.children.end();

			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
			if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf;
			if (state.IsSelected(entity)) flags |= ImGuiTreeNodeFlags_Selected;
			if (!state.filter.empty()) flags |= ImGuiTreeNodeFlags_DefaultOpen;
			flags |= ImGuiTreeNodeFlags_AllowOverlap; // the Hide and Lock buttons sit on the row
			const bool hidden = registry.HasComponent<graphics::Hidden>(entity);
			const bool locked = registry.HasComponent<ecs::Locked>(entity);

			ImGui::PushID(static_cast<int>(entity.id));
			const float rowRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
			if (hidden) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			const bool open = ImGui::TreeNodeEx(LabelOf(registry, entity).c_str(), flags);
			if (hidden) ImGui::PopStyleColor();
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
			{
				// Ctrl or Shift adds to the selection (or takes the entity out of it); a plain click selects just it.
				if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift)
					state.Toggle(entity);
				else
					state.Select(entity);
			}

			if (ImGui::BeginPopupContextItem())
			{
				if (!state.IsSelected(entity)) state.Select(entity); // right-clicking part of a selection keeps it
				if (ImGui::MenuItem("Add child")) pending = {Pending::Kind::AddChild, entity, Entity::Null};
				if (ImGui::MenuItem("Duplicate")) pending = {Pending::Kind::Duplicate, entity, Entity::Null};
				if (ImGui::MenuItem("Delete")) pending = {Pending::Kind::Delete, entity, Entity::Null};
				if (state.canSavePrefab && ImGui::MenuItem("Save as prefab..."))
				{
					state.Select(entity); // the host saves the primary selection, so it must be the clicked entity
					state.savePrefabRequested = true;
				}
				if (!state.entityCommands.empty()) ImGui::Separator();
				for (std::size_t i = 0; i < state.entityCommands.size(); ++i)
				{
					if (ImGui::MenuItem(state.entityCommands[i].label.c_str()))
						pending = {Pending::Kind::Command, entity, Entity::Null, i};
				}
				ImGui::EndPopup();
			}
			if (ImGui::BeginDragDropSource())
			{
				ImGui::SetDragDropPayload(kDragPayload, &entity, sizeof(Entity));
				ImGui::TextUnformatted(LabelOf(registry, entity).c_str());
				ImGui::EndDragDropSource();
			}
			if (ImGui::BeginDragDropTarget())
			{
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragPayload))
				{
					Entity dropped{};
					std::memcpy(&dropped, payload->Data, sizeof(Entity));
					pending = {Pending::Kind::Reparent, dropped, entity};
				}
				ImGui::EndDragDropTarget();
			}

			{
				// H hides (it and what is under it) and L locks; lit when set. Both stay in the scene file.
				bool first = true;
				const auto toggle = [&](const char* label, bool on, const char* tip) -> bool
				{
					if (first) ImGui::SameLine(rowRight - 44.0F);
					else ImGui::SameLine(0.0F, 2.0F);
					first = false;
					const ImVec4 lit = ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive);
					if (on) ImGui::PushStyleColor(ImGuiCol_Button, lit);
					else ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
					const bool pressed = ImGui::SmallButton(label);
					ImGui::PopStyleColor();
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
					return pressed;
				};
				if (toggle("H##hide", hidden, "Hide: not drawn, nor are its children (Viewport, Play and the game)"))
					ToggleTag<graphics::Hidden>(registry, state, entity);
				if (toggle("L##lock", locked, "Lock: the Viewport will not pick or move it or its children"))
					ToggleTag<ecs::Locked>(registry, state, entity);
			}

			if (open)
			{
				if (hasChildren)
				{
					// The path stops a Parent loop from drawing the same entities forever.
					path.push_back(entity);
					for (const Entity child : found->second)
					{
						if (std::find(path.begin(), path.end(), child) == path.end())
						{
							DrawNode(registry, tree, state, pending, child, path);
						}
					}
					path.pop_back();
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}

		void Apply(Registry& registry, const TypeRegistry* types, PanelState& state, const Pending& pending)
		{
			switch (pending.kind)
			{
			case Pending::Kind::None:
				break;
			case Pending::Kind::AddChild:
				state.Select(CreateEntity(registry, "New Entity", pending.target));
				break;
			case Pending::Kind::Duplicate:
			{
				if (types == nullptr) break;
				if (!state.IsSelected(pending.target)) state.Select(pending.target);
				DuplicateSelection(registry, *types, state);
				break;
			}
			case Pending::Kind::Delete:
				if (!state.IsSelected(pending.target)) state.Select(pending.target);
				DeleteSelection(registry, state);
				break;
			case Pending::Kind::Reparent:
				if (!SetParent(registry, pending.target, pending.newParent))
				{
					state.status = "can't make " + LabelOf(registry, pending.target) + " a child of " +
					               LabelOf(registry, pending.newParent) + " (it would be its own ancestor)";
				}
				break;
			case Pending::Kind::Command:
				if (pending.command < state.entityCommands.size() && state.entityCommands[pending.command].run &&
				    registry.IsAlive(pending.target))
					state.entityCommands[pending.command].run(registry, pending.target);
				break;
			}
		}
	} // namespace

	namespace detail
	{
		void DrawHierarchy(ecs::World& world, PanelState& state)
		{
			Registry& registry = world.registry;
			const TypeRegistry* types = world.resources.TryGet<TypeRegistry>();
			if (types == nullptr) ImGui::TextDisabled("No TypeRegistry resource: copies and the inspector are off.");

			if (ImGui::Button("New entity")) state.Select(CreateEntity(registry, "New Entity"));
			ImGui::SameLine();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##filter", "filter by name", &state.filter);
			if (!state.status.empty())
			{
				ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s", state.status.c_str());
			}
			ImGui::TextDisabled("%zu entities", registry.EntityCount());
			ImGui::Separator();

			const Tree tree = BuildTree(registry);
			Pending pending;
			if (ImGui::BeginChild("tree"))
			{
				std::vector<Entity> path;
				for (const Entity root : tree.roots)
					DrawNode(registry, tree, state, pending, root, path);
				ImGui::Spacing();
				ImGui::TextDisabled("(drop here for the top level)");
				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragPayload))
					{
						Entity dropped{};
						std::memcpy(&dropped, payload->Data, sizeof(Entity));
						pending = {Pending::Kind::Reparent, dropped, Entity::Null};
					}
					ImGui::EndDragDropTarget();
				}
			}
			ImGui::EndChild();
			if (pending.kind != Pending::Kind::None) state.status.clear();
			Apply(registry, types, state, pending);
		}
	} // namespace detail
} // namespace engine::editor
