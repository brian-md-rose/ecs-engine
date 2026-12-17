#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "ecs/entity.hpp"
#include "ecs/scene.hpp"
#include "grid/direction.hpp"

namespace engine::ecs
{
	class Registry;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

namespace engine::graphics
{
	class ScreenFade;
}

// Moving between maps in a tile game: which entities belong to which map, doors and stairs that lead to another
// map, entities that survive the change (the player, the party), and a fade that carries the player through
// without input getting in the way. General: it knows nothing about what a map is made of. A game loads a map by
// whatever means it likes (a scene file, a function) and tags what it creates with MapOwner. See docs/maps.md.
namespace engine::maps
{
	// Component: the entity belongs to the map with this name (a scene file's name, say). DespawnMap removes
	// everything a map owns. Entities without it belong to no map and are never despawned by one.
	struct MapOwner
	{
		std::string map;
	};

	// Component (tag): survives map changes even if it has a MapOwner. The player, followers, party members. A
	// persistent entity's children (a Parent pointing at it) are kept as well.
	struct Persistent
	{
	};

	// Where something goes: a cell of a map and the way to face on arrival. With `spawn` set, the cell comes from
	// the SpawnPoint of that name in the target map instead (so a door need not know the target's layout).
	struct WarpTarget
	{
		std::string map;
		int column = 0;
		int row = 0;
		grid::Direction facing = grid::Direction::Down;
		std::string spawn; // a SpawnPoint name in map; empty to use column and row

		[[nodiscard]] bool operator==(const WarpTarget&) const = default;
	};

	// Component: a door, stairs or map edge. Stepping onto its cell (column, row, in the map it belongs to) with a
	// WarpTrigger actor takes that actor to toMap. Put the warp itself on a cell the actor can enter.
	struct Warp
	{
		int column = 0;
		int row = 0;
		std::string toMap;
		int toColumn = 0;
		int toRow = 0;
		grid::Direction toFacing = grid::Direction::Down;
		std::string toSpawn; // a SpawnPoint name in toMap; empty to use toColumn and toRow

		[[nodiscard]] WarpTarget Target() const
		{
			return {.map = toMap, .column = toColumn, .row = toRow, .facing = toFacing, .spawn = toSpawn};
		}
	};

	// Component: a named place in a map where an actor can arrive, so warps can say "the cave's front door"
	// instead of a cell.
	struct SpawnPoint
	{
		std::string name;
		int column = 0;
		int row = 0;
		grid::Direction facing = grid::Direction::Down;
	};

	// Component (tag): a GridActor that takes warps, the player. Others walk over warps harmlessly.
	struct WarpTrigger
	{
	};

	// Destroys every entity owned by map (MapOwner.map == map) that is not Persistent, with everything under it.
	// Returns how many entities were destroyed. Applies at once, so call it between updates, outside Each.
	std::size_t DespawnMap(ecs::Registry& registry, std::string_view map);

	// Destroys every entity that has a MapOwner and is not Persistent, whatever the map.
	std::size_t DespawnAllMaps(ecs::Registry& registry);

	// The SpawnPoint called name, or nullopt. Looks at every SpawnPoint in the registry, which after a map
	// change is the new map's (the old map's are despawned).
	struct SpawnCell
	{
		int column = 0;
		int row = 0;
		grid::Direction facing = grid::Direction::Down;
	};
	[[nodiscard]] std::optional<SpawnCell> FindSpawn(ecs::Registry& registry, std::string_view name);

	// The first SpawnPoint in the registry (the first one the scene listed), whatever its name, or nullopt. For a
	// new game's first map, where there is no warp to say which spawn to use.
	[[nodiscard]] std::optional<SpawnCell> FirstSpawn(ecs::Registry& registry);

	// Loads the scene file `file` into registry and gives every entity it created that has no MapOwner one,
	// MapOwner{map}, so DespawnMap(registry, map) later removes them all. An entity that already has a MapOwner
	// keeps it. Issues (errors and warnings) come back in the result as from ecs::LoadSceneFile; if the load
	// fails, nothing is created or tagged. settings, if given, is filled as LoadSceneFile does.
	[[nodiscard]] ecs::SceneLoadResult LoadMapScene(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                                const std::filesystem::path& file, std::string_view map,
	                                                ecs::SceneSettings* settings = nullptr);

	// Where target puts an actor in the map now loaded: its spawn point if it names one that exists, else its own
	// cell and facing. A spawn name that is not found falls back to the cell.
	[[nodiscard]] SpawnCell ResolveTarget(ecs::Registry& registry, const WarpTarget& target);

	// Puts actor (a GridActor) on the cell target resolves to, facing as it says, standing still, and drawn there
	// at once (no slide from where it was). Does nothing if actor has no GridActor.
	void PlaceActor(ecs::Registry& registry, ecs::Entity actor, const WarpTarget& target);
	// The same for a cell already chosen, such as FirstSpawn's.
	void PlaceActorAt(ecs::Registry& registry, ecs::Entity actor, const SpawnCell& cell);

	// The warp under a WarpTrigger actor that has just finished a step (GridMotion::arrived), if any. nullopt
	// when no actor arrived on a warp.
	[[nodiscard]] std::optional<WarpTarget> ArrivedWarp(ecs::Registry& registry);

	// The map change itself: fade out, load the new map while the screen is covered, fade in.
	//
	//     transition.load = [](ecs::World& world, const maps::WarpTarget& target) {
	//         maps::DespawnMap(world.registry, currentMap);
	//         LoadMyScene(world, target.map);                 // creates entities with MapOwner
	//         maps::PlaceActor(world.registry, player, target);
	//     };
	//
	// While Busy() the game should ignore the player's input (WarpSystem does not look for warps then either), so a
	// step cannot be taken into a map that is about to vanish.
	class MapTransition
	{
	public:
		enum class Phase
		{
			Idle,
			FadingOut,
			FadingIn
		};

		float fadeOutSeconds = 0.25f;
		float fadeInSeconds = 0.25f;

		// Called once per change while the screen is covered: swap the maps.
		std::function<void(ecs::World&, const WarpTarget&)> load;

		// Starts a change to target. False (and nothing happens) if one is already under way.
		bool Request(WarpTarget target);

		[[nodiscard]] bool Busy() const noexcept { return phase != Phase::Idle; }
		[[nodiscard]] Phase GetPhase() const noexcept { return phase; }

		// Advances the change against fade and world. Called by MapTransitionSystem.
		void Update(ecs::World& world, graphics::ScreenFade& fade, double dt);

		// As Update for a game with no ScreenFade: the change happens at once, with no fade.
		void UpdateWithoutFade(ecs::World& world);

	private:
		Phase phase = Phase::Idle;
		WarpTarget pending{};
	};

	// Add to Phase::Update after GridActorSystem. Runs MapTransition (resource) against ScreenFade (resource); with no
	// ScreenFade a change happens at once.
	void MapTransitionSystem(ecs::World& world, const ecs::FrameContext& context);

	// Add to Phase::Update after GridActorSystem and before MapTransitionSystem. When a WarpTrigger actor has
	// arrived on a Warp and no change is under way, asks the MapTransition resource to go there.
	void WarpSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::maps
