#include "editor/tilelayertool.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ecs/name.hpp"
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

		// What the editor chose from the layer list; the tool's functions share it.
		struct State
		{
			ecs::Entity chosen = ecs::Entity::Null;
		};

		// Every tile layer, lowest entity id first.
		std::vector<ecs::Entity> LayersOf(ecs::World& world)
		{
			std::vector<ecs::Entity> layers;
			world.registry.Each<TileLayer>([&](ecs::Entity entity, const TileLayer&)
			{
				layers.push_back(entity);
			});
			std::ranges::sort(layers, {}, &ecs::Entity::id);
			return layers;
		}

		bool IsLayer(ecs::World& world, ecs::Entity entity)
		{
			return !entity.IsNull() && world.registry.IsAlive(entity) &&
			       world.registry.TryGetComponent<TileLayer>(entity) != nullptr;
		}

		// The layer chosen in the list, else the one `pick` returns, else the lowest id.
		ecs::Entity LayerOf(ecs::World& world, const Pick& pick, const State& state)
		{
			if (IsLayer(world, state.chosen)) return state.chosen;
			if (pick)
			{
				const ecs::Entity picked = pick(world);
				if (IsLayer(world, picked)) return picked;
			}
			const std::vector<ecs::Entity> layers = LayersOf(world);
			return layers.empty() ? ecs::Entity::Null : layers.front();
		}

		// The colour for a cell's flags: red for solid, blue for water, yellow for a ledge, green for the game's own.
		std::uint32_t FlagColor(std::uint32_t flags)
		{
			if ((flags & tilemap::kSolid) != 0) return 0xE03030A0U;
			if ((flags & tilemap::kWater) != 0) return 0x3070E0A0U;
			constexpr std::uint32_t kOneWay =
			    tilemap::kOneWayUp | tilemap::kOneWayDown | tilemap::kOneWayLeft | tilemap::kOneWayRight;
			if ((flags & kOneWay) != 0) return 0xE0C030A0U;
			if ((flags & ~(tilemap::kFirstGameFlag - 1U)) != 0) return 0x30C050A0U;
			return 0;
		}
	} // namespace

	GridTool TileLayerTool(std::size_t tileCount, std::function<ecs::Entity(ecs::World&)> pick)
	{
		GridTool tool;
		const auto state = std::make_shared<State>();
		tool.grid = [pick, state](ecs::World& world) -> std::optional<GridInfo>
		{
			const ecs::Entity entity = LayerOf(world, pick, *state);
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
		const auto labels = [](std::size_t count)
		{
			std::vector<std::string> names;
			for (std::size_t number = 1; number <= count; ++number)
				names.push_back("Tile " + std::to_string(number));
			return names;
		};
		if (tileCount != 0)
			tool.palette = labels(tileCount);
		else
			tool.paletteSize = [pick, state](ecs::World& world) -> std::size_t
			{
				const ecs::Entity entity = LayerOf(world, pick, *state);
				if (entity.IsNull()) return 0;
				const Tileset* tileset = world.registry.TryGetComponent<Tileset>(
				    world.registry.GetComponent<TileLayer>(entity).tileset);
				return tileset == nullptr ? 0 : static_cast<std::size_t>(std::max(tileset->TileCount(), 0));
			};
		if (tileCount == 0)
			tool.paletteOf = [pick, state, labels](ecs::World& world)
			{
				const ecs::Entity entity = LayerOf(world, pick, *state);
				if (entity.IsNull()) return std::vector<std::string>{};
				const Tileset* tileset =
				    world.registry.TryGetComponent<Tileset>(world.registry.GetComponent<TileLayer>(entity).tileset);
				return labels(tileset == nullptr ? 0 : static_cast<std::size_t>(std::max(tileset->TileCount(), 0)));
			};
		tool.paint = [pick, state, tileCount](ecs::World& world, std::size_t kind, GridCell cell)
		{
			if (tileCount != 0 && kind >= tileCount) return;
			const ecs::Entity entity = LayerOf(world, pick, *state);
			if (entity.IsNull()) return;
			auto& layer = world.registry.GetComponent<TileLayer>(entity);
			const Tileset* tileset = world.registry.TryGetComponent<Tileset>(layer.tileset);
			if (tileset == nullptr || static_cast<int>(kind) >= tileset->TileCount()) return;
			tilemap::SetTile(layer, {cell.column, cell.row}, static_cast<tilemap::TileId>(kind) + 1);
		};
		tool.kindAt = [pick, state](ecs::World& world, GridCell cell) -> std::optional<std::size_t>
		{
			const ecs::Entity entity = LayerOf(world, pick, *state);
			if (entity.IsNull()) return std::nullopt;
			const tilemap::TileId id =
			    tilemap::TileAt(world.registry.GetComponent<TileLayer>(entity), {cell.column, cell.row});
			if (id <= tilemap::kNoTile) return std::nullopt;
			return static_cast<std::size_t>(id) - 1;
		};
		tool.erase = [pick, state](ecs::World& world, GridCell cell)
		{
			const ecs::Entity entity = LayerOf(world, pick, *state);
			if (entity.IsNull()) return;
			tilemap::SetTile(world.registry.GetComponent<TileLayer>(entity), {cell.column, cell.row}, tilemap::kNoTile);
		};
		tool.problems = [pick, state](ecs::World& world)
		{
			const ecs::Entity entity = LayerOf(world, pick, *state);
			return entity.IsNull()
			           ? std::string()
			           : std::string(tilemap::Problem(world.registry, world.registry.GetComponent<TileLayer>(entity)));
		};
		tool.overlays.push_back({.name = "Properties",
		                         .color = [](ecs::World& world, GridCell cell)
		{
			// A cell no layer with `properties` covers reads as solid to CellFlags (the map edge), but nothing there
			// declared it, so nothing is drawn.
			bool covered = false;
			world.registry.Each<TileLayer>([&](ecs::Entity, const TileLayer& layer)
			{
				covered = covered || (layer.properties && tilemap::InBounds(layer, {cell.column, cell.row}));
			});
			if (!covered) return std::uint32_t{0};
			return FlagColor(tilemap::CellFlags(world.registry, {cell.column, cell.row}));
		}});
		tool.layers = [](ecs::World& world)
		{
			std::vector<std::string> names;
			for (const ecs::Entity entity : LayersOf(world))
			{
				const auto* name = world.registry.TryGetComponent<ecs::Name>(entity);
				names.push_back(name != nullptr && !name->value.empty() ? name->value
				                                                        : "Layer " + std::to_string(entity.id));
			}
			return names;
		};
		tool.selectedLayer = [pick, state](ecs::World& world)
		{
			const std::vector<ecs::Entity> layers = LayersOf(world);
			const auto found = std::ranges::find(layers, LayerOf(world, pick, *state));
			return static_cast<std::size_t>(found - layers.begin());
		};
		tool.selectLayer = [state](ecs::World& world, std::size_t index)
		{
			const std::vector<ecs::Entity> layers = LayersOf(world);
			if (index < layers.size()) state->chosen = layers[index];
		};
		return tool;
	}
} // namespace engine::editor
