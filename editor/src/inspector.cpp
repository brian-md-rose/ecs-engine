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

		// Draws one component's fields (the primary entity's values) and writes back the ones the user changed to every
		// entity of `targets` that has the component. A field that differs across them is shown as mixed.
		void DrawComponent(Registry& registry, const TypeInfo& type, Entity entity, PanelState& state,
		                   const std::vector<Entity>& all, const LiveIds& ids, const std::vector<Entity>& targets,
		                   const PrefabOverrides& overrides, std::function<void()>& deferred)
		{
			// What this copy has changed in this component from its prefab: nothing listed means it is the prefab's.
			const std::vector<std::string>* overridden = nullptr;
			for (const auto& [name, fields] : overrides.changed)
				if (name == type.Name()) overridden = &fields;
			if (overridden != nullptr && overridden->empty())
			{
				ImGui::TextColored(ImVec4(0.4F, 0.7F, 1.0F, 1.0F), "added on this copy (not in the prefab)");
				ImGui::SameLine();
				if (ImGui::SmallButton("remove##override") && state.revertOverride)
					deferred = [&state, &registry, entity, name = type.Name()]
					{
						std::string reason;
						if (!state.revertOverride(registry, entity, name, "", reason)) state.status = reason;
					};
			}
			const void* component = type.Get(registry, entity);
			if (component == nullptr) return;
			if (const auto custom = state.inspectors.find(type.Name());
			    custom != state.inspectors.end() && custom->second)
			{
				custom->second(registry, entity);
				return;
			}
			// A filter that matches the component's name shows all its fields; otherwise only the matching ones.
			const bool wholeType = ContainsNoCase(type.Name(), state.fieldFilter);
			for (const FieldInfo& field : type.Fields())
			{
				if (!wholeType && !ContainsNoCase(field.name, state.fieldFilter)) continue;
				if (field.hints.bulk)
				{
					ImGui::TextDisabled("%s: (a long list, edited with the editor's tools)", field.name.c_str());
					continue;
				}
				JsonValue value;
				std::string error;
				if (!field.save(component, ids, value, error))
				{
					ImGui::TextDisabled("%s: %s", field.name.c_str(), error.c_str());
					continue;
				}
				const bool mixed = targets.size() > 1 && FieldIsMixed(registry, type, field, targets, ids);
				const bool fieldOverridden =
				    overridden != nullptr && !overridden->empty() &&
				    std::find(overridden->begin(), overridden->end(), field.name) != overridden->end();
				if (fieldOverridden) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4F, 0.7F, 1.0F, 1.0F));
				const bool edited = detail::EditField(field, value, registry, all, state, mixed);
				if (fieldOverridden)
				{
					ImGui::PopStyleColor();
					ImGui::SameLine();
					ImGui::PushID(field.name.c_str());
					if (ImGui::SmallButton("revert") && state.revertOverride)
						deferred = [&state, &registry, entity, name = type.Name(), fieldName = field.name]
						{
							std::string reason;
							if (!state.revertOverride(registry, entity, name, fieldName, reason)) state.status = reason;
						};
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put back the prefab's value");
					ImGui::PopID();
				}
				if (!edited) continue;
				// The undo step comes from the editor's change check, so one edit across the selection is one step.
				const std::vector<Entity>& to = targets.size() > 1 ? targets : std::vector<Entity>{entity};
				(void)SetFieldOnEntities(registry, type, field, value, to, ids, state.status);
			}
		}
	} // namespace

	namespace detail
	{
		void DrawInspector(ecs::World& world, PanelState& state)
		{
			Registry& registry = world.registry;
			const TypeRegistry* types = world.resources.TryGet<TypeRegistry>();
			if (types == nullptr)
			{
				ImGui::TextDisabled("No TypeRegistry resource, nothing to show.");
				return;
			}
			state.Prune(registry);
			if (state.selected.IsNull())
			{
				ImGui::TextDisabled("Select an entity in the Hierarchy.");
				return;
			}
			const Entity entity = state.selected;
			ImGui::Text("%s  (index %u)", LabelOf(registry, entity).c_str(), static_cast<unsigned>(entity.id));
			if (!state.extra.empty())
				ImGui::TextDisabled("%u more selected; edits apply to all of them that have the component",
				                    static_cast<unsigned>(state.extra.size()));
			if (!state.status.empty()) ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s", state.status.c_str());
			PrefabOverrides overrides;
			if (state.prefabOverrides) overrides = state.prefabOverrides(registry, entity);
			std::function<void()> deferred; // a component command or a revert, run once the components are drawn
			if (overrides.known)
			{
				ImGui::TextColored(ImVec4(0.4F, 0.7F, 1.0F, 1.0F), "%s of prefab %s",
				                   overrides.isRoot ? "Root" : "Part", overrides.prefab.c_str());
				const bool any = !overrides.changed.empty() || !overrides.removed.empty();
				if (any)
				{
					ImGui::SameLine();
					if (ImGui::SmallButton("revert all##prefab") && state.revertOverride)
						deferred = [&state, &registry, entity, overrides]
						{
							std::string error;
							for (const auto& [name, fields] : overrides.changed)
								if (!state.revertOverride(registry, entity, name, "", error)) state.status = error;
							for (const std::string& name : overrides.removed)
								if (!state.revertOverride(registry, entity, name, "", error)) state.status = error;
						};
				}
				for (const std::string& name : overrides.removed)
				{
					ImGui::TextColored(ImVec4(0.4F, 0.7F, 1.0F, 1.0F), "%s was removed on this copy", name.c_str());
					ImGui::SameLine();
					ImGui::PushID(name.c_str());
					if (ImGui::SmallButton("restore") && state.revertOverride)
						deferred = [&state, &registry, entity, name]
						{
							std::string error;
							if (!state.revertOverride(registry, entity, name, "", error)) state.status = error;
						};
					ImGui::PopID();
				}
			}
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##fieldfilter", "search components and fields", &state.fieldFilter);
			ImGui::Separator();

			const std::vector<Entity> all = registry.AllEntities();
			const LiveIds ids(registry); // once per frame, not per component
			const std::vector<Entity> selection = state.All();
			const TypeInfo* toRemove = nullptr;
			for (std::size_t i = 0; i < types->Count(); ++i)
			{
				const TypeInfo& type = types->At(i);
				if (type.IsRuntime() || !type.Has(registry, entity)) continue;
				if (!state.fieldFilter.empty() && !ContainsNoCase(type.Name(), state.fieldFilter))
				{
					const auto& fields = type.Fields();
					const bool any = std::any_of(fields.begin(), fields.end(), [&](const FieldInfo& field)
					{
						return ContainsNoCase(field.name, state.fieldFilter);
					});
					if (!any) continue;
				}
				ImGui::PushID(static_cast<int>(i));
				std::vector<Entity> targets;
				for (const Entity other : selection)
					if (type.Has(registry, other)) targets.push_back(other);
				bool keep = true;
				const bool open = ImGui::CollapsingHeader(type.Name().c_str(), &keep, ImGuiTreeNodeFlags_DefaultOpen);
				if (ImGui::BeginPopupContextItem("component menu"))
				{
					if (ImGui::MenuItem("Copy values"))
					{
						std::string error;
						const std::string text = CopyComponent(registry, type, entity, error);
						if (text.empty())
							state.status = error;
						else
							ImGui::SetClipboardText(text.c_str());
					}
					if (ImGui::MenuItem("Paste values"))
					{
						std::string error;
						const char* clip = ImGui::GetClipboardText();
						if (!PasteComponent(registry, *types, entity, clip != nullptr ? clip : "", error, &type))
							state.status = error;
						else
							state.status.clear();
					}
					bool separated = false;
					for (const PanelState::Command& command : state.componentCommands)
					{
						if (command.component != type.Name()) continue;
						if (!separated) ImGui::Separator();
						separated = true;
						if (ImGui::MenuItem(command.label.c_str()) && command.run)
							deferred = [&command, &registry, entity]
							{
								command.run(registry, entity);
							};
					}
					ImGui::EndPopup();
				}
				if (open) DrawComponent(registry, type, entity, state, all, ids, targets, overrides, deferred);
				if (!keep) toRemove = &type;
				ImGui::PopID();
			}
			if (toRemove != nullptr)
			{
				for (const Entity other : selection)
					if (toRemove->Has(registry, other)) toRemove->Remove(registry, other);
			}
			if (deferred) deferred();

			ImGui::Spacing();
			if (ImGui::BeginCombo("Add component", "choose..."))
			{
				for (std::size_t i = 0; i < types->Count(); ++i)
				{
					const TypeInfo& type = types->At(i);
					if (type.IsRuntime() || type.Has(registry, entity)) continue;
					if (!ImGui::Selectable(type.Name().c_str())) continue;
					for (const Entity other : selection)
						if (!type.Has(registry, other)) type.AddDefault(registry, other);
				}
				ImGui::EndCombo();
			}
		}
	} // namespace detail
} // namespace engine::editor
