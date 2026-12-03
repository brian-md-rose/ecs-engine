#include "editor/tilelayertool.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::editor
{
	namespace
	{
		using tilemap::TileLayer;
		using tilemap::Tileset;

		// Shared by the tool's functions, which each copy it.
		using Pick = std::function<ecs::Entity(ecs::World&)>;

		ecs::Entity LayerOf(ecs::World& world, const Pick& pick)
		{
			if (pick)
			{
				const ecs::Entity picked = pick(world);
				if (!picked.IsNull() && world.registry.IsAlive(picked) &&
				    world.registry.TryGetComponent<TileLayer>(picked) != nullptr)
					return picked;
			}
			ecs::Entity first = ecs::Entity::Null;
			world.registry.Each<TileLayer>([&](ecs::Entity entity, const TileLayer&)
			{
				if (first.IsNull() || entity.id < first.id) first = entity;
			});
			return first;
		}
	} // namespace

	GridTool TileLayerTool(std::size_t tileCount, std::function<ecs::Entity(ecs::World&)> pick)
	{
		GridTool tool;
		tool.grid = [pick](ecs::World& world) -> std::optional<GridInfo>
		{
			const ecs::Entity entity = LayerOf(world, pick);
			if (entity.IsNull()) return std::nullopt;
			const auto& layer = world.registry.GetComponent<TileLayer>(entity);
			const Tileset* tileset = world.registry.TryGetComponent<Tileset>(layer.tileset);
			const auto* transform = world.registry.TryGetComponent<graphics::Transform>(entity);
			if (tileset == nullptr || transform == nullptr || tileset->tileWidth <= 0 || tileset->tileHeight <= 0)
				return std::nullopt;
			return GridInfo{.columns = layer.width,
			                .rows = layer.height,
			                .x = transform->position.x,
			                .y = transform->position.y,
			                .cellWidth = static_cast<float>(tileset->tileWidth),
			                .cellHeight = static_cast<float>(tileset->tileHeight)};
		};
		for (std::size_t number = 1; number <= tileCount; ++number)
			tool.palette.push_back("Tile " + std::to_string(number));
		tool.paint = [pick, tileCount](ecs::World& world, std::size_t kind, GridCell cell)
		{
			if (kind >= tileCount) return;
			const ecs::Entity entity = LayerOf(world, pick);
			if (entity.IsNull()) return;
			auto& layer = world.registry.GetComponent<TileLayer>(entity);
			const Tileset* tileset = world.registry.TryGetComponent<Tileset>(layer.tileset);
			if (tileset == nullptr || static_cast<int>(kind) >= tileset->TileCount()) return;
			tilemap::SetTile(layer, {cell.column, cell.row}, static_cast<tilemap::TileId>(kind) + 1);
		};
		tool.kindAt = [pick](ecs::World& world, GridCell cell) -> std::optional<std::size_t>
		{
			const ecs::Entity entity = LayerOf(world, pick);
			if (entity.IsNull()) return std::nullopt;
			const tilemap::TileId id =
			    tilemap::TileAt(world.registry.GetComponent<TileLayer>(entity), {cell.column, cell.row});
			if (id <= tilemap::kNoTile) return std::nullopt;
			return static_cast<std::size_t>(id) - 1;
		};
		tool.erase = [pick](ecs::World& world, GridCell cell)
		{
			const ecs::Entity entity = LayerOf(world, pick);
			if (entity.IsNull()) return;
			tilemap::SetTile(world.registry.GetComponent<TileLayer>(entity), {cell.column, cell.row}, tilemap::kNoTile);
		};
		tool.problems = [pick](ecs::World& world)
		{
			const ecs::Entity entity = LayerOf(world, pick);
			return entity.IsNull()
			           ? std::string()
			           : std::string(tilemap::Problem(world.registry, world.registry.GetComponent<TileLayer>(entity)));
		};
		return tool;
	}
} // namespace engine::editor
