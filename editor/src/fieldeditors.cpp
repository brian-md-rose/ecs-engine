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

		constexpr std::size_t kMaxJsonDepth = 6;

		// Picks an entity (or none) from the live entities. Returns true and the new id when the choice changed.
		bool EntityCombo(const char* label, const Registry& registry, const std::vector<Entity>& all,
		                 std::optional<std::int64_t>& id)
		{
			std::string current = "(none)";
			if (id)
			{
				current = "(missing)";
				for (const Entity entity : all)
				{
					if (static_cast<std::int64_t>(entity.id) == *id) current = LabelOf(registry, entity);
				}
			}
			bool changed = false;
			if (ImGui::BeginCombo(label, current.c_str()))
			{
				if (ImGui::Selectable("(none)", !id))
				{
					id.reset();
					changed = true;
				}
				for (const Entity entity : all)
				{
					const auto entityId = static_cast<std::int64_t>(entity.id);
					ImGui::PushID(static_cast<int>(entity.id));
					if (ImGui::Selectable(LabelOf(registry, entity).c_str(), id && *id == entityId))
					{
						id = entityId;
						changed = true;
					}
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			return changed;
		}

		// Edits any JSON value in place: numbers as drag boxes, bool, text, and arrays and objects of those.
		// A fallback for a field with a codec of its own, such as a Color or a Position.
		bool EditJson(const char* label, JsonValue& value, std::size_t depth)
		{
			if (depth > kMaxJsonDepth)
			{
				ImGui::TextDisabled("%s: (too deep)", label);
				return false;
			}
			if (const auto flag = value.AsBool())
			{
				bool edited = *flag;
				if (!ImGui::Checkbox(label, &edited)) return false;
				value = JsonValue(edited);
				return true;
			}
			if (value.IsInt())
			{
				std::int64_t number = *value.AsInt();
				if (!ImGui::DragScalar(label, ImGuiDataType_S64, &number, 1.0F)) return false;
				value = JsonValue(number);
				return true;
			}
			if (value.IsDouble())
			{
				double number = *value.AsDouble();
				if (!ImGui::DragScalar(label, ImGuiDataType_Double, &number, 0.05F)) return false;
				value = JsonValue(number);
				return true;
			}
			if (const auto text = value.AsString())
			{
				std::string edited(*text);
				if (!ImGui::InputText(label, &edited)) return false;
				value = JsonValue(std::move(edited));
				return true;
			}
			if (const JsonArray* items = value.AsArray())
			{
				JsonArray edited = *items;
				bool changed = false;
				if (ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen))
				{
					for (std::size_t i = 0; i < edited.size(); ++i)
					{
						ImGui::PushID(static_cast<int>(i));
						changed |= EditJson(std::to_string(i).c_str(), edited[i], depth + 1);
						ImGui::PopID();
					}
					ImGui::TreePop();
				}
				if (changed) value = JsonValue(std::move(edited));
				return changed;
			}
			if (const core::JsonObject* members = value.AsObject())
			{
				core::JsonObject edited = *members;
				bool changed = false;
				if (ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen))
				{
					for (auto& [key, member] : edited)
					{
						ImGui::PushID(key.c_str());
						changed |= EditJson(key.c_str(), member, depth + 1);
						ImGui::PopID();
					}
					ImGui::TreePop();
				}
				if (changed) value = JsonValue(std::move(edited));
				return changed;
			}
			ImGui::TextDisabled("%s: (empty)", label);
			return false;
		}

		// A text field picked from a list. A value that is not in the list is shown as it is, marked, and stays
		// until another is picked.
		bool EditChoice(const char* label, const std::vector<std::string>& choices, JsonValue& value,
		                bool takesDrops = false, DragKind dropKind = DragKind::Sprite)
		{
			const std::string current(value.AsString().value_or(""));
			const bool known = std::find(choices.begin(), choices.end(), current) != choices.end();
			const std::string shown = known || current.empty() ? current : current + " (not in the list)";
			bool changed = false;
			if (ImGui::BeginCombo(label, shown.c_str()))
			{
				for (const std::string& choice : choices)
				{
					if (!ImGui::Selectable(choice.c_str(), choice == current)) continue;
					value = JsonValue(choice);
					changed = true;
				}
				ImGui::EndCombo();
			}
			// An asset dragged from the Assets panel and dropped on the box sets the name, if the list has it.
			if (takesDrops)
				if (const auto dropped = AssetDropTarget({dropKind});
				    dropped && std::find(choices.begin(), choices.end(), dropped->name) != choices.end())
				{
					value = JsonValue(dropped->name);
					changed = true;
				}
			return changed;
		}

		std::optional<graphics::PixelRect> RectOf(const JsonValue& value)
		{
			const core::JsonObject* members = value.AsObject();
			if (members == nullptr) return std::nullopt;
			graphics::PixelRect rect;
			for (const auto& [key, member] : *members)
			{
				const auto number = member.AsInt();
				if (!number) continue;
				const int whole = static_cast<int>(*number);
				if (key == "x") rect.x = whole;
				if (key == "y") rect.y = whole;
				if (key == "width") rect.width = whole;
				if (key == "height") rect.height = whole;
			}
			return rect;
		}

		JsonValue RectJson(const graphics::PixelRect& rect)
		{
			core::JsonObject members;
			members.emplace_back("x", JsonValue(static_cast<std::int64_t>(rect.x)));
			members.emplace_back("y", JsonValue(static_cast<std::int64_t>(rect.y)));
			members.emplace_back("width", JsonValue(static_cast<std::int64_t>(rect.width)));
			members.emplace_back("height", JsonValue(static_cast<std::int64_t>(rect.height)));
			return JsonValue(std::move(members));
		}

		// A picker of sprite names for a rectangle in the atlas: the sprites of the catalog that the game can draw.
		// Picking one writes its rectangle; the combo shows the name whose rectangle the field holds, if any.
		bool EditSpriteSource(const AssetCatalog& assets,
		                      const std::function<std::optional<graphics::PixelRect>(const std::string&)>& rectOf,
		                      JsonValue& value)
		{
			const std::optional<graphics::PixelRect> current = RectOf(value);
			std::string shown = "(custom rectangle)";
			std::vector<std::pair<std::string, graphics::PixelRect>> options;
			for (const std::string& name : assets.Names(ecs::AssetKind::Sprite))
			{
				const std::optional<graphics::PixelRect> rect = rectOf(name);
				if (!rect) continue;
				options.emplace_back(name, *rect);
				if (current && *current == *rect && shown == "(custom rectangle)") shown = name;
			}
			bool changed = false;
			if (ImGui::BeginCombo("picture", shown.c_str()))
			{
				for (const auto& [name, rect] : options)
				{
					if (!ImGui::Selectable(name.c_str(), name == shown)) continue;
					value = RectJson(rect);
					changed = true;
				}
				ImGui::EndCombo();
			}
			if (const auto dropped = AssetDropTarget({DragKind::Sprite}))
				for (const auto& [name, rect] : options)
					if (name == dropped->name)
					{
						value = RectJson(rect);
						changed = true;
					}
			return changed;
		}
	} // namespace

	namespace detail
	{
		// One field, by its registered kind. True if the user changed it, with the new value in `value`.
		bool EditField(const FieldInfo& field, JsonValue& value, const Registry& registry,
		               const std::vector<Entity>& all, const PanelState& state, bool mixed)
		{
			const AssetCatalog* assets = state.assets.get();
			const char* label = field.name.c_str();
			// A field that differs across the selection shows "-" (numbers) or is tinted (everything else).
			const char* format = mixed ? "-" : nullptr;
			if (mixed) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0F, 0.75F, 0.3F, 1.0F));
			bool changed = false;
			if (field.hints.readOnly) ImGui::BeginDisabled();
			switch (field.kind)
			{
			case FieldKind::String:
				if (field.hints.assetKind != ecs::AssetKind::None && assets != nullptr &&
				    !assets->Names(field.hints.assetKind).empty())
				{
					// The files found under the assets folder (the Assets panel lists the same ones), cut down to the
					// names the game accepts when the field says which those are.
					std::vector<std::string> names = assets->Names(field.hints.assetKind);
					const std::vector<std::string>& usable = field.hints.choices;
					if (!usable.empty())
						std::erase_if(names, [&usable](const std::string& name)
						{
							return std::find(usable.begin(), usable.end(), name) == usable.end();
						});
					changed = EditChoice(label, names.empty() ? usable : names, value, true,
					                     DragKindFor(field.hints.assetKind));
					break;
				}
				if (!field.hints.choices.empty())
				{
					changed = EditChoice(label, field.hints.choices, value);
					break;
				}
				changed = EditJson(label, value, 0);
				break;
			case FieldKind::Bool:
				changed = EditJson(label, value, 0);
				break;
			case FieldKind::Int:
			case FieldKind::Float:
			{
				const bool isInt = field.kind == FieldKind::Int;
				if (field.hints.min && field.hints.max)
				{
					if (isInt)
					{
						auto number = value.AsInt().value_or(0);
						auto low = static_cast<std::int64_t>(*field.hints.min);
						auto high = static_cast<std::int64_t>(*field.hints.max);
						if (ImGui::SliderScalar(label, ImGuiDataType_S64, &number, &low, &high, format))
						{
							value = JsonValue(number);
							changed = true;
						}
					}
					else
					{
						double number = value.AsDouble().value_or(0.0);
						double low = *field.hints.min;
						double high = *field.hints.max;
						if (ImGui::SliderScalar(label, ImGuiDataType_Double, &number, &low, &high, format))
						{
							value = JsonValue(number);
							changed = true;
						}
					}
				}
				else if (isInt)
				{
					auto number = value.AsInt().value_or(0);
					if (ImGui::DragScalar(label, ImGuiDataType_S64, &number, 1.0F, nullptr, nullptr, format))
					{
						value = JsonValue(number);
						changed = true;
					}
				}
				else
				{
					double number = value.AsDouble().value_or(0.0);
					if (ImGui::DragScalar(label, ImGuiDataType_Double, &number, 0.05F, nullptr, nullptr, format))
					{
						value = JsonValue(number);
						changed = true;
					}
				}
				break;
			}
			case FieldKind::Enum:
			{
				const std::string current(value.AsString().value_or(""));
				if (ImGui::BeginCombo(label, current.c_str()))
				{
					for (const std::string& name : field.enumNames)
					{
						if (ImGui::Selectable(name.c_str(), name == current))
						{
							value = JsonValue(name);
							changed = true;
						}
					}
					ImGui::EndCombo();
				}
				break;
			}
			case FieldKind::Entity:
			{
				std::optional<std::int64_t> id = value.AsInt();
				if (EntityCombo(label, registry, all, id))
				{
					value = id ? JsonValue(*id) : JsonValue();
					changed = true;
				}
				break;
			}
			case FieldKind::EntityList:
			{
				JsonArray items = value.AsArray() != nullptr ? *value.AsArray() : JsonArray{};
				if (ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen))
				{
					for (std::size_t i = 0; i < items.size(); ++i)
					{
						ImGui::PushID(static_cast<int>(i));
						std::optional<std::int64_t> id = items[i].AsInt();
						if (EntityCombo("##entity", registry, all, id) && id)
						{
							items[i] = JsonValue(*id);
							changed = true;
						}
						ImGui::SameLine();
						if (ImGui::SmallButton("x"))
						{
							items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
							changed = true;
							ImGui::PopID();
							break;
						}
						ImGui::PopID();
					}
					std::optional<std::int64_t> added;
					if (EntityCombo("add", registry, all, added) && added)
					{
						items.emplace_back(*added);
						changed = true;
					}
					ImGui::TreePop();
				}
				if (changed) value = JsonValue(std::move(items));
				break;
			}
			case FieldKind::Custom:
				if (field.hints.assetKind == ecs::AssetKind::Sprite && assets != nullptr && state.spriteRect)
					changed = EditSpriteSource(*assets, state.spriteRect, value);
				changed |= EditJson(label, value, 0);
				break;
			}
			if (field.hints.readOnly) ImGui::EndDisabled();
			if (mixed)
			{
				ImGui::PopStyleColor();
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Different values on the selected entities");
			}
			if (!field.hints.tooltip.empty() && ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", field.hints.tooltip.c_str());
			return changed;
		}
	} // namespace detail
} // namespace engine::editor
