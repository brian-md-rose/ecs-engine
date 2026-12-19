#pragma once

#include <cstdint>
#include <optional>

#include "ecs/entity.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/registry.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

// Private to the scripting module: what Lua sees of an entity.
namespace engine::scripting::detail
{
	// Entity references never appear in script-built or script-read components: a handle has no id in a file. A field
	// of type Entity is therefore refused with the field's own error.
	class NoEntityIds final : public ecs::IEntityIds
	{
	public:
		[[nodiscard]] std::optional<std::int64_t> IdOf(ecs::Entity) const override { return std::nullopt; }
		[[nodiscard]] std::optional<ecs::Entity> EntityOf(std::int64_t) const override { return std::nullopt; }
	};

	// What Lua sees of an entity: a generation-checked handle. It never owns the entity, and every
	// call checks that the entity is still alive, so a stale reference fails safely.
	struct EntityRef
	{
		ecs::World* world = nullptr;
		ecs::Entity entity = ecs::Entity::Null;
		const bool* closing = nullptr; // the owning manager's shutdown flag

		[[nodiscard]] bool IsValid() const { return world != nullptr && world->registry.IsAlive(entity); }
		void Destroy() const
		{
			// Deferred: the entity goes when the phase's commands are applied, not mid-callback.
			if (IsValid() && !*closing) world->commands.Destroy(entity);
		}
		[[nodiscard]] bool HasTransform() const
		{
			return IsValid() && world->registry.HasComponent<graphics::Transform>(entity);
		}
		[[nodiscard]] float X() const
		{
			if (!HasTransform()) return 0;
			return world->registry.GetComponent<graphics::Transform>(entity).position.x;
		}
		[[nodiscard]] float Y() const
		{
			if (!HasTransform()) return 0;
			return world->registry.GetComponent<graphics::Transform>(entity).position.y;
		}
		[[nodiscard]] bool SetPosition(float x, float y) const
		{
			if (!HasTransform()) return false;
			graphics::Transform& transform = world->registry.GetComponent<graphics::Transform>(entity);
			transform.position = {x, y};
			return true;
		}
		[[nodiscard]] bool Equals(const EntityRef& other) const
		{
			return entity.id == other.entity.id && entity.generation == other.entity.generation;
		}
	};
} // namespace engine::scripting::detail
