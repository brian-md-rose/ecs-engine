#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstdint>
#include <functional>

#include "core/random.hpp"
#include "ecs/entity.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::ecs
{
	class Registry;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

// Characters that wander: a villager who ambles about a plaza, a wild creature that stays in the tall grass. Give a
// GridActor a Wander and it stands for a random pause, then takes one step in a random direction, over and over,
// without leaving its area. It only asks the actor for steps (grid::Request), so walls, water, ledges and other
// actors stop it the way they stop anything else, and the actor's own speed and facing apply.
//
//     registry.Add<grid::GridActor>(npc, grid::GridActor{.column = 5, .row = 8});
//     registry.Add<grid::Wander>(npc, grid::Wander{.radius = 2});    // home is where it starts
//
//     scheduler.Add(ecs::Phase::Update, grid::WanderSystem);          // before grid::GridActorSystem
//
// Which cells it may step onto, beyond the map's own rules, is Wander::onlyOn / Wander::avoid (tile flags) and, for
// anything else, the `allowed` callback of UpdateWanderers. Stop one for a conversation with Wander::paused.
//
// A request is held for the whole update, as GridActor does for held keys, so an update longer than a step (a slow
// frame at a high speed) can take it several cells in the one direction; a fixed update shorter than a step takes one.
namespace engine::grid
{
	struct Wander
	{
		// The middle of its area. When `homeSet` is false the actor's own cell on its first update becomes the home.
		int homeColumn = 0;
		int homeRow = 0;
		bool homeSet = false;
		// How far from home it may stray, in cells along each axis (a square). Negative means no limit.
		int radius = 3;
		// It stands for a random time from minPause to maxPause seconds between steps.
		float minPause = 0.5f;
		float maxPause = 2.0f;
		// If not 0, it steps only onto cells that have at least one of these flags (wild creatures: the grass).
		std::uint32_t onlyOn = 0;
		// It never steps onto a cell with any of these flags (a villager that keeps off the flowerbeds).
		std::uint32_t avoid = 0;
		// Set by the game to make it stand still (during dialogue); the pause timer does not run meanwhile.
		bool paused = false;

		// The pause left. Read-only for a game: negative means a new pause is chosen next update.
		float wait = -1.0f;
	};

	// Whether `wander` lets its actor step onto `cell`: inside its area and by its flag rules. The map's own rules
	// (walls, other actors) are the actor's business, not looked at here.
	[[nodiscard]] bool WanderAllows(ecs::Registry& registry, const Wander& wander, tilemap::Cell cell);

	// A rule of your own: whether the entity may step onto `cell`. Called only for cells the walker could enter, while
	// the registry is being iterated, so it must not create or destroy entities or add or remove components.
	using WanderRule = std::function<bool(ecs::Entity entity, tilemap::Cell cell)>;

	// Advances every Wander by `seconds`: counts down the pause of each actor that is standing, then asks it for a
	// step in a random allowed direction (or stays put if there is none, and tries again after another pause). Uses
	// `random` for every choice, so the same seed gives the same walks. Run it before UpdateGridActors.
	void UpdateWanderers(ecs::Registry& registry, float seconds, core::Random& random, const WanderRule& allowed = {});

	// The random numbers WanderSystem uses; add one to the world's resources to choose the seed (or to save and
	// restore it). Without it, WanderSystem makes one with seed 1.
	struct WanderRandom
	{
		core::Random random{1};
	};

	// UpdateWanderers for a Scheduler: add it to Phase::Update, before GridActorSystem.
	void WanderSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::grid
