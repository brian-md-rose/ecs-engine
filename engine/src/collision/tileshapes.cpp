#include "collision/tileshapes.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::collision
{
	std::uint32_t PackShape(const TileShape& shape) noexcept
	{
		const auto byte = [](int value) { return static_cast<std::uint32_t>(std::clamp(value, 0, 255)); };
		return static_cast<std::uint32_t>(shape.kind) | (byte(shape.leftHeight) << 8) | (byte(shape.rightHeight) << 16);
	}

	TileShape UnpackShape(std::uint32_t packed) noexcept
	{
		const std::uint32_t kind = packed & 0xFFU;
		if (kind > static_cast<std::uint32_t>(ShapeKind::Slope)) return {};
		return {static_cast<ShapeKind>(kind), static_cast<int>((packed >> 8) & 0xFFU),
		        static_cast<int>((packed >> 16) & 0xFFU)};
	}

	int SolidHeight(const TileShape& shape, int column, int tileSize) noexcept
	{
		switch (shape.kind)
		{
		case ShapeKind::Solid:
			return tileSize;
		case ShapeKind::Slope:
		{
			if (tileSize <= 0) return 0;
			// The surface at the middle of the column, in pixels up from the tile's bottom.
			const double along = (static_cast<double>(column) + 0.5) / static_cast<double>(tileSize);
			const double height = shape.leftHeight + (shape.rightHeight - shape.leftHeight) * along;
			return std::clamp(static_cast<int>(std::floor(height + 0.5)), 0, tileSize);
		}
		case ShapeKind::Empty:
		case ShapeKind::TopOnly:
			break;
		}
		return 0;
	}

	TileGrid::TileGrid(int columnCount, int rowCount, int size)
	    : tileSize(std::max(size, 1)), columns(std::max(columnCount, 0)), rows(std::max(rowCount, 0)),
	      cells(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows))
	{
	}

	void TileGrid::Set(int column, int row, const TileShape& shape)
	{
		if (column < 0 || row < 0 || column >= columns || row >= rows) return;
		cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column)] = shape;
	}

	TileShape TileGrid::At(int column, int row) const noexcept
	{
		if (column < 0 || row < 0 || column >= columns || row >= rows) return {};
		return cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column)];
	}

	namespace
	{
		// Floor division, so a negative pixel is in the tile before zero.
		int FloorDiv(int value, int size) noexcept
		{
			int quotient = value / size;
			if ((value % size != 0) && ((value < 0) != (size < 0))) --quotient;
			return quotient;
		}
	} // namespace

	bool TileGrid::Overlaps(const PixelBox& box) const noexcept
	{
		if (box.w <= 0 || box.h <= 0) return false;
		if (box.x < 0 || box.Right() > PixelWidth()) return true; // the walls left and right
		const int firstColumn = FloorDiv(box.x, tileSize);
		const int lastColumn = FloorDiv(box.Right() - 1, tileSize);
		const int firstRow = std::max(FloorDiv(box.y, tileSize), 0);
		const int lastRow = std::min(FloorDiv(box.Bottom() - 1, tileSize), rows - 1);
		for (int row = firstRow; row <= lastRow; ++row)
		{
			const int tileTop = row * tileSize;
			const int tileBottom = tileTop + tileSize;
			for (int column = firstColumn; column <= lastColumn; ++column)
			{
				const TileShape shape = At(column, row);
				if (shape.kind == ShapeKind::Solid) return true;
				if (shape.kind != ShapeKind::Slope) continue;
				// A slope is solid from the line down to the tile's bottom, in each pixel column.
				const int from = std::max(box.x, column * tileSize);
				const int to = std::min(box.Right(), (column + 1) * tileSize);
				for (int x = from; x < to; ++x)
				{
					const int height = SolidHeight(shape, x - column * tileSize, tileSize);
					if (height > 0 && box.Bottom() > tileBottom - height && box.y < tileBottom) return true;
				}
			}
		}
		return false;
	}

	bool TileGrid::TopOnlyUnder(const PixelBox& box) const noexcept
	{
		if (box.w <= 0 || box.Bottom() % tileSize != 0 || box.Bottom() < 0) return false;
		const int row = box.Bottom() / tileSize;
		const int firstColumn = FloorDiv(box.x, tileSize);
		const int lastColumn = FloorDiv(box.Right() - 1, tileSize);
		for (int column = firstColumn; column <= lastColumn; ++column)
		{
			if (At(column, row).kind == ShapeKind::TopOnly) return true;
		}
		return false;
	}

	namespace
	{
		int Strength(ShapeKind kind) noexcept
		{
			switch (kind)
			{
			case ShapeKind::Solid:
				return 3;
			case ShapeKind::Slope:
				return 2;
			case ShapeKind::TopOnly:
				return 1;
			case ShapeKind::Empty:
				break;
			}
			return 0;
		}
	} // namespace

	bool BuildTileGrid(ecs::Registry& registry, TileGrid& grid)
	{
		const std::optional<tilemap::MapGrid> map = tilemap::FindMapGrid(registry);
		if (!map || map->tileWidth != map->tileHeight || map->columns <= 0 || map->rows <= 0) return false;

		TileGrid built(map->columns, map->rows, map->tileWidth);
		registry.Each<tilemap::TileLayer, graphics::Transform>(
		    [&](ecs::Entity, const tilemap::TileLayer& layer, const graphics::Transform& transform)
		{
			if (!layer.properties) return;
			// A layer at another origin or tile size would land its shapes in the wrong cells: skip it.
			if (transform.position.x != map->origin.x || transform.position.y != map->origin.y) return;
			const tilemap::Tileset* tileset = registry.TryGetComponent<tilemap::Tileset>(layer.tileset);
			if (tileset == nullptr || tileset->tileWidth != map->tileWidth || tileset->tileHeight != map->tileHeight) return;
			for (int row = 0; row < std::min(layer.height, map->rows); ++row)
			{
				for (int column = 0; column < std::min(layer.width, map->columns); ++column)
				{
					const tilemap::TileId id = tilemap::TileAt(layer, {column, row});
					TileShape shape = UnpackShape(tileset->ShapeBitsOf(id));
					if (shape.kind == ShapeKind::Empty && (tileset->FlagsOf(id) & tilemap::kSolid) != 0)
					{
						shape = Shapes::Solid();
					}
					if (Strength(shape.kind) > Strength(built.At(column, row).kind)) built.Set(column, row, shape);
				}
			}
		});
		built.SetOrigin(map->origin.x, map->origin.y);
		grid = std::move(built);
		return true;
	}
} // namespace engine::collision
