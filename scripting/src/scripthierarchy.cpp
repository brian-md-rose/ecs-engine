// Lua: entity hierarchy (Parent/Children/SetParent) and component field access (Get/Set).
#include <string>

#include "core/log.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/typeregistry.hpp"
#include "entityref.hpp"
#include "scripting/scriptmanager.hpp"

namespace engine::scripting
{
	namespace
	{
		using detail::EntityRef;

		sol::object JsonToLua(sol::state_view lua, const core::JsonValue& value, int depth)
		{
			if (depth > 16 || value.IsNull()) return sol::make_object(lua, sol::lua_nil);
			if (const auto b = value.AsBool()) return sol::make_object(lua, *b);
			if (const auto i = value.AsInt()) return sol::make_object(lua, static_cast<double>(*i));
			if (const auto d = value.AsDouble()) return sol::make_object(lua, *d);
			if (const auto s = value.AsString()) return sol::make_object(lua, std::string(*s));
			sol::table table = lua.create_table();
			if (const core::JsonArray* array = value.AsArray())
			{
				int index = 1;
				for (const core::JsonValue& element : *array) table[index++] = JsonToLua(lua, element, depth + 1);
			}
			else if (const core::JsonObject* object = value.AsObject())
			{
				for (const auto& [key, member] : *object) table[key] = JsonToLua(lua, member, depth + 1);
			}
			return table;
		}
	} // namespace

	void ScriptManager::BindHierarchyApi()
	{
		sol::usertype<EntityRef> entityType = state.Lua()["Entity"];

		// The parent entity, or nil when there is none (or it was destroyed).
		entityType["Parent"] = [this](const EntityRef& self, sol::this_state view) -> sol::object
		{
			if (!self.IsValid()) return sol::make_object(view, sol::lua_nil);
			const auto* link = world->registry.TryGetComponent<ecs::Parent>(self.entity);
			if (link == nullptr || !world->registry.IsAlive(link->entity)) return sol::make_object(view, sol::lua_nil);
			return sol::make_object(view, EntityRef{world, link->entity, &closing});
		};
		// The entities whose Parent is this one, in no particular order.
		entityType["Children"] = [this](const EntityRef& self, sol::this_state view)
		{
			sol::table result = sol::state_view(view).create_table();
			if (!self.IsValid()) return result;
			int index = 1;
			for (const ecs::Entity child : ecs::ChildrenOf(world->registry, self.entity))
				result[index++] = EntityRef{world, child, &closing};
			return result;
		};
		// Queued. nil (or no argument) removes the parent. An entity cannot become its own ancestor.
		entityType["SetParent"] = [this](const EntityRef& self, sol::stack_object argument)
		{
			if (!self.IsValid() || closing) return false;
			// Only a missing or nil argument unparents; anything else must be a live entity.
			const bool none = argument.get_type() == sol::type::none || argument.get_type() == sol::type::lua_nil;
			sol::optional<EntityRef> parent;
			if (!none)
			{
				parent = argument.as<sol::optional<EntityRef>>();
				if (!parent || !parent->IsValid()) return false;
			}
			PendingOp op;
			op.kind = PendingOp::Kind::SetParent;
			op.entity = self.entity;
			op.unparent = !parent;
			op.owner = parent ? parent->entity : ecs::Entity::Null;
			pendingOps.push_back(std::move(op));
			return true;
		};
		// A copy of the component's fields as a table, or nil if the entity lacks it. Changing the table changes
		// nothing: use Set.
		entityType["Get"] = [this](const EntityRef& self, const std::string& name, sol::this_state view) -> sol::object
		{
			const ecs::TypeInfo* info = FindType(name);
			if (!self.IsValid() || info == nullptr || !info->Has(world->registry, self.entity))
				return sol::make_object(view, sol::lua_nil);
			core::JsonValue json;
			ecs::Issues issues;
			if (!info->Save(world->registry, self.entity, detail::NoEntityIds{}, json, issues, name))
			{
				// Quiet: a script may poll this every frame, and the usual cause is an entity-valued field.
				return sol::make_object(view, sol::lua_nil);
			}
			return JsonToLua(view, json, 0);
		};
		// Queued. Changes only the fields in the table (the others keep their values); adds the component when the
		// entity lacks it.
		entityType["Set"] = [this](const EntityRef& self, const std::string& name, const sol::object& fields)
		{
			if (!self.IsValid() || fields.get_type() != sol::type::table) return false;
			if (name == "Parent")
			{
				core::LogError("[LUA ERROR] Set: use SetParent to change an entity's parent");
				return false;
			}
			return QueueAdd(self.entity, name, &fields, PendingOp::Kind::MergeComponent);
		};
	}
} // namespace engine::scripting
