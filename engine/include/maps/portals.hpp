#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "ecs/registry.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "maps/maps.hpp"

// Doors for games that move freely (platformers, top-down action), where Warp's cell and GridActor do not fit.
// A Portal is a rectangle in a map that leads to a named FreeSpawn in another map; a body with PortalTrigger that
// overlaps it takes the door. It reuses the MapTransition fade and load callback of the grid maps, with the
// WarpTarget carrying the target map and spawn name.
//
//     // in room scene "cave":  Portal{width 32, height 64, toMap "forest", toSpawn "cave door"} at the door's top-left
//     // in room scene "forest": FreeSpawn{name "cave door"} at the arrival point
//     world.resources.Emplace<maps::MapTransition>().load = [&](ecs::World& w, const maps::WarpTarget& t) {
//         maps::DespawnMap(w.registry, current);
//         LoadMyScene(w, t.map);
//         maps::PlaceAtFreeSpawn(w.registry, player, t.spawn);
//     };
//     scheduler.Add(ecs::Phase::Update, maps::PortalSystem);     // before MapTransitionSystem
namespace engine::maps
{
	// Component: a door. The entity's Transform position is the top-left corner; the rectangle is width x height
	// world pixels. Registered for scenes as "Portal".
	struct Portal
	{
		float width = 0.0f;
		float height = 0.0f;
		std::string toMap;
		std::string toSpawn; // a FreeSpawn name in toMap

		[[nodiscard]] WarpTarget Target() const { return {.map = toMap, .spawn = toSpawn}; }
	};

	// Component: a named arrival point in a map, at the entity's Transform position (where PlaceAtFreeSpawn puts a
	// body's Transform). Registered for scenes as "FreeSpawn".
	struct FreeSpawn
	{
		std::string name;
		// 1 faces right, -1 faces left, for a game that flips a sprite. Not used by the engine itself.
		int facing = 1;
	};

	// Component (tag): a body that takes portals, the player. Needs a Transform; its Collider (if it has one) is the
	// area that must touch the portal, else its Transform position is the point. Registered as "PortalTrigger".
	struct PortalTrigger
	{
	};

	struct FreeSpawnPoint
	{
		graphics::Position position{};
		int facing = 1;
	};

	// The FreeSpawn called name in the registry (the loaded map's, since a map change despawns the old one), or
	// nullopt.
	[[nodiscard]] std::optional<FreeSpawnPoint> FindFreeSpawn(const ecs::Registry& registry, std::string_view name);

	// The first FreeSpawn in scene order (lowest StableId, else highest and leftmost; see ecs::SceneOrderLess), for a new game's first map; nullopt if there is none.
	[[nodiscard]] std::optional<FreeSpawnPoint> FirstFreeSpawn(const ecs::Registry& registry);

	// Puts body (Transform) on the spawn called name: sets its position, zeroes its collision::Velocity if it has
	// one, and makes it draw there with no slide (Interpolation). Returns the spawn it used, or nullopt (and does
	// nothing) if there is no such spawn or body.
	std::optional<FreeSpawnPoint> PlaceAtFreeSpawn(ecs::Registry& registry, ecs::Entity body, std::string_view name);
	// The same for a point already chosen, such as FirstFreeSpawn's.
	void PlaceAt(ecs::Registry& registry, ecs::Entity body, const FreeSpawnPoint& point);

	// The portal a PortalTrigger body is touching, as a WarpTarget, or nullopt. When it touches several, the first
	// found in scene order (ecs::SceneOrderLess: by StableId, else position) wins, not by entity number.
	[[nodiscard]] std::optional<WarpTarget> TouchedPortal(const ecs::Registry& registry);

	// Add to Phase::Update before MapTransitionSystem. When a PortalTrigger body touches a Portal and no change is
	// under way, asks the MapTransition resource to go there. Like WarpSystem, a game ignores input while Busy().
	void PortalSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::maps
