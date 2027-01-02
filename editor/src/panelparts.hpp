#pragma once

// Private to the editor: the parts of the Hierarchy and Inspector panels, each in a file of its own
// (hierarchypanel.cpp, fieldeditors.cpp, inspector.cpp). entitypanels.cpp registers them and holds PanelState.
#include <vector>

#include "core/json.hpp"
#include "ecs/entity.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "editor/entitypanels.hpp"

namespace engine::editor::detail
{
	// The Hierarchy panel's contents: the filter box and the entity tree, with drag and drop and the right-click menu.
	void DrawHierarchy(ecs::World& world, PanelState& state);

	// The Inspector panel's contents: the selection's components, each with its fields.
	void DrawInspector(ecs::World& world, PanelState& state);

	// One field, by its registered kind. True if the user changed it, with the new value in `value`. `mixed` marks a
	// field that differs across a multiple selection.
	bool EditField(const ecs::FieldInfo& field, core::JsonValue& value, const ecs::Registry& registry,
	               const std::vector<ecs::Entity>& all, const PanelState& state, bool mixed = false);
} // namespace engine::editor::detail
