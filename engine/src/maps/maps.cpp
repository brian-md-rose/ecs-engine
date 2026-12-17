#include "maps/maps.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ecs/commandbuffer.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/interpolation.hpp"
#include "graphics/screenfade.hpp"
#include "grid/gridactor.hpp"

namespace engine::maps
{
	namespace
	{
		// The entities to keep: persistent ones and everything under them.
		[[nodiscard]] std::unordered_set<ecs::Entity> KeptEntities(ecs::Registry& registry)
		{
			std::unordered_set<ecs::Entity> kept;
			std::vector<ecs::Entity> roots;
			registry.Each<Persistent>([&](ecs::Entity entity, const Persistent&) { roots.push_back(entity); });
			for (const ecs::Entity root : roots)
			{
				kept.insert(root);
				for (const ecs::Entity child : ecs::DescendantsOf(registry, root))
					kept.insert(child);
			}
			return kept;
		}

		template <typename Matches> std::size_t DespawnWhere(ecs::Registry& registry, Matches&& matches)
		{
			const std::unordered_set<ecs::Entity> kept = KeptEntities(registry);
			std::vector<ecs::Entity> doomed;
			registry.Each<MapOwner>(
			    [&](ecs::Entity entity, const MapOwner& owner)
			    {
				    if (matches(owner) && !kept.contains(entity)) doomed.push_back(entity);
			    });
			std::size_t destroyed = 0;
			for (const ecs::Entity entity : doomed)
			{
				if (!registry.IsAlive(entity)) continue; // went with a parent
				// Children go too, unless they are persistent (a persistent child of a doomed parent is kept).
				for (const ecs::Entity child : ecs::DescendantsOf(registry, entity))
				{
					if (!registry.IsAlive(child) || kept.contains(child)) continue;
					registry.Destroy(child);
					++destroyed;
				}
				registry.Destroy(entity);
				++destroyed;
			}

			// A kept entity whose parent went with the map is no longer anyone's child.
			std::vector<ecs::Entity> orphans;
			registry.Each<ecs::Parent>(
			    [&](ecs::Entity entity, const ecs::Parent& parent)
			    {
				    if (!registry.IsAlive(parent.entity) && kept.contains(entity)) orphans.push_back(entity);
			    });
			for (const ecs::Entity orphan : orphans)
				registry.Remove<ecs::Parent>(orphan);
			return destroyed;
		}
	} // namespace

	std::size_t DespawnMap(ecs::Registry& registry, std::string_view map)
	{
		return DespawnWhere(registry, [map](const MapOwner& owner) { return owner.map == map; });
	}

	std::size_t DespawnAllMaps(ecs::Registry& registry)
	{
		return DespawnWhere(registry, [](const MapOwner&) { return true; });
	}

	std::optional<SpawnCell> FindSpawn(ecs::Registry& registry, std::string_view name)
	{
		std::optional<SpawnCell> found;
		registry.Each<SpawnPoint>(
		    [&](ecs::Entity, const SpawnPoint& spawn)
		    {
			    if (!found && spawn.name == name)
				    found = SpawnCell{.column = spawn.column, .row = spawn.row, .facing = spawn.facing};
		    });
		return found;
	}

	std::optional<SpawnCell> FirstSpawn(ecs::Registry& registry)
	{
		std::optional<SpawnCell> found;
		registry.Each<SpawnPoint>(
		    [&](ecs::Entity, const SpawnPoint& spawn)
		    {
			    if (!found) found = SpawnCell{.column = spawn.column, .row = spawn.row, .facing = spawn.facing};
		    });
		return found;
	}

	ecs::SceneLoadResult LoadMapScene(ecs::Registry& registry, const ecs::TypeRegistry& types,
	                                  const std::filesystem::path& file, std::string_view map,
	                                  ecs::SceneSettings* settings)
	{
		ecs::SceneLoadResult result = ecs::LoadSceneFile(registry, types, file, settings);
		for (const ecs::Entity entity : result.entities)
		{
			if (!registry.HasComponent<MapOwner>(entity)) registry.Add<MapOwner>(entity, MapOwner{std::string(map)});
		}
		return result;
	}

	SpawnCell ResolveTarget(ecs::Registry& registry, const WarpTarget& target)
	{
		if (!target.spawn.empty())
		{
			if (const std::optional<SpawnCell> spawn = FindSpawn(registry, target.spawn)) return *spawn;
		}
		return {.column = target.column, .row = target.row, .facing = target.facing};
	}

	void PlaceActor(ecs::Registry& registry, ecs::Entity actor, const WarpTarget& target)
	{
		PlaceActorAt(registry, actor, ResolveTarget(registry, target));
	}

	void PlaceActorAt(ecs::Registry& registry, ecs::Entity actor, const SpawnCell& cell)
	{
		if (!registry.IsAlive(actor) || !registry.HasComponent<grid::GridActor>(actor)) return;
		grid::GridActor& grid = registry.GetComponent<grid::GridActor>(actor);
		grid.column = cell.column;
		grid.row = cell.row;
		grid.facing = cell.facing;
		if (grid::GridMotion* motion = registry.TryGetComponent<grid::GridMotion>(actor))
			*motion = grid::GridMotion{};
		grid::SnapActorToCell(registry, actor); // only this actor, other actors keep their requests
		if (registry.HasComponent<graphics::Interpolation>(actor))
			registry.GetComponent<graphics::Interpolation>(actor).hasPrevious = false;
	}

	std::optional<WarpTarget> ArrivedWarp(ecs::Registry& registry)
	{
		std::vector<tilemap::Cell> arrivals;
		registry.Each<grid::GridActor, grid::GridMotion, WarpTrigger>(
		    [&](ecs::Entity, const grid::GridActor& actor, const grid::GridMotion& motion, const WarpTrigger&)
		    {
			    if (motion.arrived) arrivals.push_back(grid::CellOf(actor));
		    });
		if (arrivals.empty()) return std::nullopt;

		std::optional<WarpTarget> found;
		registry.Each<Warp>(
		    [&](ecs::Entity, const Warp& warp)
		    {
			    if (found) return;
			    for (const tilemap::Cell& cell : arrivals)
			    {
				    if (cell.column == warp.column && cell.row == warp.row)
				    {
					    found = warp.Target();
					    return;
				    }
			    }
		    });
		return found;
	}

	bool MapTransition::Request(WarpTarget target)
	{
		if (Busy()) return false;
		pending = std::move(target);
		phase = Phase::FadingOut;
		return true;
	}

	void MapTransition::Update(ecs::World& world, graphics::ScreenFade& fade, double dt)
	{
		switch (phase)
		{
		case Phase::Idle:
			return;
		case Phase::FadingOut:
			fade.FadeOut(fadeOutSeconds);
			fade.Update(dt);
			if (fade.IsCovered())
			{
				if (load)
				{
					const WarpTarget target = pending; // load may do anything to the world, this included
					load(world, target);
				}
				phase = Phase::FadingIn;
				fade.FadeIn(fadeInSeconds);
				if (fade.IsClear()) phase = Phase::Idle; // a fade of no length is over at once
			}
			return;
		case Phase::FadingIn:
			fade.Update(dt);
			if (fade.IsClear()) phase = Phase::Idle;
			return;
		}
	}

	void MapTransition::UpdateWithoutFade(ecs::World& world)
	{
		if (phase == Phase::Idle) return;
		if (load)
		{
			const WarpTarget target = pending;
			load(world, target);
		}
		phase = Phase::Idle;
	}

	void MapTransitionSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		MapTransition* transition = world.resources.TryGet<MapTransition>();
		graphics::ScreenFade* fade = world.resources.TryGet<graphics::ScreenFade>();
		if (transition == nullptr) return;
		if (fade == nullptr)
			transition->UpdateWithoutFade(world);
		else
			transition->Update(world, *fade, context.dt);
	}

	void WarpSystem(ecs::World& world, const ecs::FrameContext&)
	{
		MapTransition* transition = world.resources.TryGet<MapTransition>();
		if (transition == nullptr || transition->Busy()) return;
		if (std::optional<WarpTarget> target = ArrivedWarp(world.registry)) transition->Request(std::move(*target));
	}
} // namespace engine::maps
