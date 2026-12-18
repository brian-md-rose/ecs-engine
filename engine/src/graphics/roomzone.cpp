#include "graphics/roomzone.hpp"

#include "ecs/stableid.hpp"

namespace engine::graphics
{
	std::size_t BuildCameraZones(const ecs::Registry& registry, CameraZones& zones, std::vector<ecs::Entity>* entities)
	{
		zones.Clear();
		if (entities != nullptr) entities->clear();
		std::size_t added = 0;
		for (const ecs::Entity entity : ecs::InSceneOrder(registry, registry.EntitiesOf<RoomZone>()))
		{
			const RoomZone* room = registry.TryGetComponent<RoomZone>(entity);
			const Transform* transform = registry.TryGetComponent<Transform>(entity);
			if (room == nullptr || transform == nullptr) continue;
			const CameraZone zone{transform->position, {room->width, room->height}, room->transition};
			if (!zones.Add(zone)) continue;
			if (entities != nullptr) entities->push_back(entity);
			++added;
		}
		return added;
	}
} // namespace engine::graphics
