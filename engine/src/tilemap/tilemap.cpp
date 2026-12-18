#include "tilemap/tilemap.hpp"

#include <algorithm>
#include <cmath>

#include "ecs/registry.hpp"
#include "graphics/spritelibrary.hpp"

namespace engine::tilemap
{
	int Tileset::Columns() const noexcept
	{
		return tileWidth > 0 ? source.width / tileWidth : 0;
	}

	int Tileset::TileCount() const noexcept
	{
		return tileHeight > 0 ? Columns() * (source.height / tileHeight) : 0;
	}

	graphics::PixelRect Tileset::Rect(TileId id) const noexcept
	{
		if (id <= kNoTile || id > TileCount()) return {};
		const int index = id - 1;
		const int columns = Columns();
		return {.x = source.x + (index % columns) * tileWidth,
		        .y = source.y + (index / columns) * tileHeight,
		        .width = tileWidth,
		        .height = tileHeight};
	}

	std::uint32_t Tileset::FlagsOf(TileId id) const noexcept
	{
		if (id <= kNoTile) return 0;
		const auto index = static_cast<std::size_t>(id - 1);
		return index < flags.size() ? flags[index] : 0;
	}

	std::uint32_t Tileset::ShapeBitsOf(TileId id) const noexcept
	{
		if (id <= kNoTile) return 0;
		const auto index = static_cast<std::size_t>(id - 1);
		return index < shapes.size() ? shapes[index] : 0;
	}

	bool InBounds(const TileLayer& layer, Cell cell) noexcept
	{
		return cell.column >= 0 && cell.row >= 0 && cell.column < layer.width && cell.row < layer.height;
	}

	TileId TileAt(const TileLayer& layer, Cell cell) noexcept
	{
		if (!InBounds(layer, cell)) return kNoTile;
		const auto index = static_cast<std::size_t>(cell.row) * static_cast<std::size_t>(layer.width) +
		                   static_cast<std::size_t>(cell.column);
		return index < layer.tiles.size() ? layer.tiles[index] : kNoTile;
	}

	bool SetTile(TileLayer& layer, Cell cell, TileId id)
	{
		if (!InBounds(layer, cell)) return false;
		const auto size = static_cast<std::size_t>(layer.width) * static_cast<std::size_t>(layer.height);
		if (layer.tiles.size() < size) layer.tiles.resize(size, kNoTile);
		layer.tiles[static_cast<std::size_t>(cell.row) * static_cast<std::size_t>(layer.width) +
		            static_cast<std::size_t>(cell.column)] = id;
		return true;
	}

	void ResizeLayer(TileLayer& layer, int width, int height)
	{
		width = std::max(width, 0);
		height = std::max(height, 0);
		std::vector<std::int32_t> resized(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), kNoTile);
		for (int row = 0; row < std::min(height, layer.height); ++row)
		{
			for (int column = 0; column < std::min(width, layer.width); ++column)
			{
				resized[static_cast<std::size_t>(row) * static_cast<std::size_t>(width) +
				        static_cast<std::size_t>(column)] = TileAt(layer, {column, row});
			}
		}
		layer.tiles = std::move(resized);
		layer.width = width;
		layer.height = height;
	}

	Cell CellAt(const Tileset& tileset, graphics::Position local) noexcept
	{
		if (tileset.tileWidth <= 0 || tileset.tileHeight <= 0) return {};
		return {.column = static_cast<int>(std::floor(local.x / static_cast<float>(tileset.tileWidth))),
		        .row = static_cast<int>(std::floor(local.y / static_cast<float>(tileset.tileHeight)))};
	}

	graphics::Position CellOrigin(const Tileset& tileset, Cell cell) noexcept
	{
		return {static_cast<float>(cell.column * tileset.tileWidth), static_cast<float>(cell.row * tileset.tileHeight)};
	}

	std::uint32_t FlagsAt(ecs::Registry& registry, const TileLayer& layer, Cell cell)
	{
		const Tileset* tileset = registry.TryGetComponent<Tileset>(layer.tileset);
		return tileset == nullptr ? 0 : tileset->FlagsOf(TileAt(layer, cell));
	}

	std::uint32_t CellFlags(ecs::Registry& registry, Cell cell)
	{
		std::uint32_t flags = 0;
		bool inside = false;
		registry.Each<TileLayer>([&](ecs::Entity, const TileLayer& layer)
		{
			if (!layer.properties || !InBounds(layer, cell)) return;
			inside = true;
			flags |= FlagsAt(registry, layer, cell);
		});
		return inside ? flags : static_cast<std::uint32_t>(kSolid);
	}

	std::optional<MapGrid> FindMapGrid(ecs::Registry& registry)
	{
		std::optional<MapGrid> grid;
		std::uint32_t lowest = 0;
		registry.Each<TileLayer, graphics::Transform>(
		    [&](ecs::Entity entity, const TileLayer& layer, const graphics::Transform& transform)
		{
			if (!layer.properties || (grid && entity.id >= lowest)) return;
			const Tileset* tileset = registry.TryGetComponent<Tileset>(layer.tileset);
			if (tileset == nullptr || tileset->tileWidth <= 0 || tileset->tileHeight <= 0) return;
			lowest = entity.id;
			grid = MapGrid{.origin = transform.position,
			               .tileWidth = tileset->tileWidth,
			               .tileHeight = tileset->tileHeight,
			               .columns = layer.width,
			               .rows = layer.height};
		});
		return grid;
	}

	std::optional<graphics::CameraBounds> MapBounds(ecs::Registry& registry)
	{
		const std::optional<MapGrid> grid = FindMapGrid(registry);
		if (!grid) return std::nullopt;
		return graphics::CameraBounds{.topLeft = grid->origin,
		                              .size = {static_cast<float>(grid->columns * grid->tileWidth),
		                                       static_cast<float>(grid->rows * grid->tileHeight)}};
	}

	const char* Problem(ecs::Registry& registry, const TileLayer& layer)
	{
		if (layer.width < 0 || layer.height < 0) return "the layer has a negative size";
		const Tileset* tileset = registry.TryGetComponent<Tileset>(layer.tileset);
		if (tileset == nullptr) return "the layer's tileset is not an entity with a Tileset";
		if (tileset->tileWidth <= 0 || tileset->tileHeight <= 0) return "the tileset has no tile size";
		if (tileset->TileCount() == 0) return "the tileset's picture is smaller than one tile";
		const auto size = static_cast<std::size_t>(layer.width) * static_cast<std::size_t>(layer.height);
		if (layer.tiles.size() != size) return "the layer's tiles do not number width * height";
		return "";
	}
} // namespace engine::tilemap

namespace engine::tilemap
{
	std::size_t ResolveTilesetSprites(ecs::Registry& registry, const graphics::SpriteLibrary& library,
	                                  std::vector<std::string>* missing)
	{
		std::size_t resolved = 0;
		registry.Each<Tileset>([&](ecs::Entity, Tileset& tileset)
		{
			if (tileset.sprite.empty()) return;
			if (const std::optional<graphics::PixelRect> region = library.Region(tileset.sprite))
			{
				tileset.source = *region;
				++resolved;
			}
			else if (missing != nullptr)
				missing->push_back(tileset.sprite);
		});
		return resolved;
	}
} // namespace engine::tilemap
