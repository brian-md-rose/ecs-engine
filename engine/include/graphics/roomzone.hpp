#pragma once
#include <cstddef>
#include <vector>

#include "ecs/registry.hpp"
#include "graphics/camerazones.hpp"

// Camera rooms as scene data: put a RoomZone on an entity with a Transform and the room is part of the scene, so a
// room's camera limits are authored with the room and removed with it (give the entity a MapOwner and DespawnMap
// takes it away). BuildCameraZones fills a CameraZones from every RoomZone in the registry.
//
//     registry.Add<graphics::Transform>(room, {.position = {640, 0}});
//     registry.Add<graphics::RoomZone>(room, {.width = 640, .height = 360});
//     std::vector<ecs::Entity> rooms;
//     graphics::BuildCameraZones(registry, zones, &rooms);   // after a room loads or unloads
//     // zones.Current() is an index into rooms, so rooms[*zones.Current()] is the room entity
namespace engine::graphics
{
	// Component: a camera room. The Transform position is the room's top-left corner in world pixels.
	// Registered for scenes as "RoomZone".
	struct RoomZone
	{
		float width = 0.0f; // world pixels; a zone with no area is skipped
		float height = 0.0f;
		// Seconds the camera limits take to glide into this room. 0 cuts at once; negative uses
		// CameraZones::defaultTransition.
		float transition = -1.0f;
	};

	// Clears `zones` and adds a zone for every entity with a RoomZone and a Transform, in scene order (ecs::SceneOrderLess, so the order does not depend on entity numbers). If
	// `entities` is given, it is filled with the entity of each added zone, so zone index i is entities[i].
	// Returns how many zones were added. Rebuilding drops the current room (the next Update picks one with no
	// glide), so call it when rooms load or unload and then CameraZones::Snap the target.
	std::size_t BuildCameraZones(const ecs::Registry& registry, CameraZones& zones,
	                             std::vector<ecs::Entity>* entities = nullptr);
} // namespace engine::graphics
