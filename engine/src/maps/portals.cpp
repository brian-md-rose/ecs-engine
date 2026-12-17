#include "maps/portals.hpp"

#include <vector>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "collision/shapes.hpp"
#include "ecs/scheduler.hpp"
#include "graphics/interpolation.hpp"

namespace engine::maps
{
	std::optional<FreeSpawnPoint> FindFreeSpawn(const ecs::Registry& registry, std::string_view name)
	{
		for (const ecs::Entity entity : registry.AllEntities())
		{
			const FreeSpawn* spawn = registry.TryGetComponent<FreeSpawn>(entity);
			const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (spawn != nullptr && transform != nullptr && spawn->name == name)
				return FreeSpawnPoint{transform->position, spawn->facing};
		}
		return std::nullopt;
	}

	std::optional<FreeSpawnPoint> FirstFreeSpawn(const ecs::Registry& registry)
	{
		for (const ecs::Entity entity : registry.AllEntities())
		{
			const FreeSpawn* spawn = registry.TryGetComponent<FreeSpawn>(entity);
			const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (spawn != nullptr && transform != nullptr) return FreeSpawnPoint{transform->position, spawn->facing};
		}
		return std::nullopt;
	}

	void PlaceAt(ecs::Registry& registry, const ecs::Entity body, const FreeSpawnPoint& point)
	{
		if (!registry.IsAlive(body)) return;
		graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(body);
		if (transform == nullptr) return;
		transform->position = point.position;
		if (collision::Velocity* velocity = registry.TryGetComponent<collision::Velocity>(body)) *velocity = {};
		if (graphics::Interpolation* interpolation = registry.TryGetComponent<graphics::Interpolation>(body))
			interpolation->hasPrevious = false;
	}

	std::optional<FreeSpawnPoint> PlaceAtFreeSpawn(ecs::Registry& registry, const ecs::Entity body,
	                                               std::string_view name)
	{
		if (!registry.IsAlive(body) || !registry.HasComponent<graphics::Transform>(body)) return std::nullopt;
		const std::optional<FreeSpawnPoint> point = FindFreeSpawn(registry, name);
		if (point) PlaceAt(registry, body, *point);
		return point;
	}

	std::optional<WarpTarget> TouchedPortal(const ecs::Registry& registry)
	{
		std::vector<collision::Shape> bodies;
		for (const ecs::Entity entity : registry.AllEntities())
		{
			if (!registry.HasComponent<PortalTrigger>(entity)) continue;
			const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (transform == nullptr) continue;
			const collision::Collider* collider = registry.TryGetComponent<collision::Collider>(entity);
			bodies.push_back(collider != nullptr
			                     ? collision::WorldShape(*collider, *transform)
			                     : collision::Shape::OfBox({transform->position.x, transform->position.y, 0.0f, 0.0f}));
		}
		if (bodies.empty()) return std::nullopt;
		for (const ecs::Entity entity : registry.AllEntities())
		{
			const Portal* portal = registry.TryGetComponent<Portal>(entity);
			const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (portal == nullptr || transform == nullptr) continue;
			const collision::Box area{transform->position.x, transform->position.y, portal->width, portal->height};
			for (const collision::Shape& body : bodies)
			{
				const collision::Box box = collision::BoundsOf(body);
				// A body with no size (a bare point) counts when it is inside the rectangle.
				const bool touching =
				    (box.w <= 0.0f && box.h <= 0.0f)
				        ? (box.x >= area.x && box.x < area.Right() && box.y >= area.y && box.y < area.Bottom())
				        : collision::Overlaps(collision::Shape::OfBox(area), body);
				if (touching) return portal->Target();
			}
		}
		return std::nullopt;
	}

	void PortalSystem(ecs::World& world, const ecs::FrameContext&)
	{
		MapTransition* transition = world.resources.TryGet<MapTransition>();
		if (transition == nullptr || transition->Busy()) return;
		if (std::optional<WarpTarget> target = TouchedPortal(world.registry)) transition->Request(std::move(*target));
	}
} // namespace engine::maps
