#include "editor/mapobjecttool.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "grid/gridactor.hpp"
#include "maps/maps.hpp"

namespace engine::editor
{
	namespace
	{
		constexpr std::uint32_t kWarpColor = 0xFF8020FFU;
		constexpr std::uint32_t kSpawnColor = 0x40D0FFFFU;
		constexpr std::uint32_t kActorColor = 0x60E060FFU;

		template <typename T>
		std::vector<ecs::Entity> At(ecs::World& world, GridCell cell)
		{
			std::vector<ecs::Entity> found;
			world.registry.Each<T>(
			    [&](ecs::Entity entity, const T& object)
			    {
				    if (object.column == cell.column && object.row == cell.row) found.push_back(entity);
			    });
			return found;
		}

		void Remove(ecs::World& world, const std::vector<ecs::Entity>& entities)
		{
			for (const ecs::Entity entity : entities)
				world.registry.Destroy(entity);
		}
	} // namespace

	GridTool WithMapObjects(GridTool base)
	{
		GridTool tool = base;
		tool.palette.emplace_back("Warp");
		tool.palette.emplace_back("Spawn point");
		if (base.paletteSize) tool.paletteSize = [base](ecs::World& world) { return base.paletteSize(world) + 2; };
		if (base.paletteOf)
			tool.paletteOf = [base](ecs::World& world)
			{
				std::vector<std::string> palette = base.paletteOf(world);
				palette.emplace_back("Warp");
				palette.emplace_back("Spawn point");
				return palette;
			};

		tool.paint = [base](ecs::World& world, std::size_t kind, GridCell cell)
		{
			const std::size_t tiles = PaletteSize(base, world);
			if (kind < tiles)
			{
				if (base.paint) base.paint(world, kind, cell);
				return;
			}
			if (kind == tiles)
			{
				if (!At<maps::Warp>(world, cell).empty()) return;
				const ecs::Entity entity = world.registry.Create();
				world.registry.Add<ecs::Name>(entity, ecs::Name{"Warp"});
				maps::Warp warp;
				warp.column = cell.column;
				warp.row = cell.row;
				world.registry.Add<maps::Warp>(entity, std::move(warp));
			}
			else if (kind == tiles + 1)
			{
				if (!At<maps::SpawnPoint>(world, cell).empty()) return;
				const ecs::Entity entity = world.registry.Create();
				world.registry.Add<ecs::Name>(entity, ecs::Name{"Spawn point"});
				maps::SpawnPoint spawn;
				spawn.column = cell.column;
				spawn.row = cell.row;
				world.registry.Add<maps::SpawnPoint>(entity, std::move(spawn));
			}
		};
		// Tiles only, so Fill, Copy and Stamp leave the objects alone.
		tool.kindAt = base.kindAt;
		tool.erase = [base](ecs::World& world, GridCell cell)
		{
			if (base.erase) base.erase(world, cell);
			Remove(world, At<maps::Warp>(world, cell));
			Remove(world, At<maps::SpawnPoint>(world, cell));
		};
		tool.markers = [base](ecs::World& world)
		{
			std::vector<GridMarker> markers = base.markers ? base.markers(world) : std::vector<GridMarker>{};
			world.registry.Each<maps::Warp>(
			    [&](ecs::Entity, const maps::Warp& warp)
			    {
				    markers.push_back({.cell = {warp.column, warp.row},
				                       .label = warp.toMap.empty() ? "Warp" : "Warp to " + warp.toMap,
				                       .color = kWarpColor,
				                       .facing = warp.toFacing});
			    });
			world.registry.Each<maps::SpawnPoint>(
			    [&](ecs::Entity, const maps::SpawnPoint& spawn)
			    {
				    markers.push_back({.cell = {spawn.column, spawn.row},
				                       .label = spawn.name.empty() ? "Spawn" : spawn.name,
				                       .color = kSpawnColor,
				                       .facing = spawn.facing});
			    });
			world.registry.Each<grid::GridActor>(
			    [&](ecs::Entity entity, const grid::GridActor& actor)
			    {
				    const auto* name = world.registry.TryGetComponent<ecs::Name>(entity);
				    markers.push_back({.cell = {actor.column, actor.row},
				                       .label = name != nullptr ? name->value : "Actor",
				                       .color = kActorColor,
				                       .facing = actor.facing});
			    });
			return markers;
		};
		return tool;
	}
} // namespace engine::editor
