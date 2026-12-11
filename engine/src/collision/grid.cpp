#include "collision/grid.hpp"

#include <cmath>

namespace engine::collision
{
	void UniformGrid::Configure(float x, float y, float width, float height, float cell)
	{
		originX = x;
		originY = y;
		cellSize = cell > 1.0F ? cell : 1.0F; // also catches NaN
		const auto cellsAcross = [this](float extent) {
			const float count = std::ceil(extent / cellSize);
			// Compared as a float first, so a huge, infinite or NaN size cannot overflow the conversion. An area bigger
			// than the cap allows is still correct: the edge cells take what lies beyond them.
			return count >= 1.0F ? static_cast<int>(std::min(count, static_cast<float>(kMaxCellsAcross))) : 1;
		};
		columns = cellsAcross(width);
		rows = cellsAcross(height);
		cellStart.assign(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows) + 1, 0U);
		cellItems.clear();
		built = false;
	}

	void UniformGrid::Clear() noexcept
	{
		items.clear();
		built = false;
	}

	UniformGrid::CellRange UniformGrid::Cover(const Box& bounds) const noexcept
	{
		const auto cellOf = [this](float value, float origin, int count) {
			const float cell = std::floor((value - origin) / cellSize);
			// Compared as a float first so a huge or infinite coordinate cannot overflow the conversion.
			return cell > 0.0F ? static_cast<int>(std::min(cell, static_cast<float>(count - 1))) : 0; // NaN and below the edge: 0
		};
		return {cellOf(bounds.x, originX, columns), cellOf(bounds.y, originY, rows),
		        cellOf(bounds.Right(), originX, columns), cellOf(bounds.Bottom(), originY, rows)};
	}

	void UniformGrid::Build()
	{
		const std::size_t cellCount = static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows);
		if (cellStart.size() != cellCount + 1) cellStart.assign(cellCount + 1, 0U);
		std::fill(cellStart.begin(), cellStart.end(), 0U);

		// Count the cells each item covers, then lay the lists out back to back.
		for (const Item& item : items)
		{
			const CellRange range = Cover(BoundsOf(item.shape));
			for (int cy = range.y0; cy <= range.y1; ++cy)
			{
				for (int cx = range.x0; cx <= range.x1; ++cx)
				{
					++cellStart[static_cast<std::size_t>(cy * columns + cx) + 1];
				}
			}
		}
		for (std::size_t cell = 0; cell < cellCount; ++cell) cellStart[cell + 1] += cellStart[cell];

		cellItems.resize(cellStart[cellCount]);
		cursor.assign(cellStart.begin(), cellStart.end() - 1);
		for (std::uint32_t i = 0; i < items.size(); ++i)
		{
			const CellRange range = Cover(BoundsOf(items[i].shape));
			for (int cy = range.y0; cy <= range.y1; ++cy)
			{
				for (int cx = range.x0; cx <= range.x1; ++cx)
				{
					cellItems[cursor[static_cast<std::size_t>(cy * columns + cx)]++] = i;
				}
			}
		}

		lastSeen.assign(items.size(), 0U);
		stamp = 0;
		built = true;
	}

	void UniformGrid::Collect(const Shape& shape, LayerMask mask, QueryStats& stats)
	{
		found.clear();
		if (!built) return;
		++stamp;
		if (stamp == 0) // wrapped: forget every old stamp
		{
			std::fill(lastSeen.begin(), lastSeen.end(), 0U);
			stamp = 1;
		}
		const CellRange range = Cover(BoundsOf(shape));
		for (int cy = range.y0; cy <= range.y1; ++cy)
		{
			for (int cx = range.x0; cx <= range.x1; ++cx)
			{
				const auto cell = static_cast<std::size_t>(cy * columns + cx);
				for (std::uint32_t at = cellStart[cell]; at < cellStart[cell + 1]; ++at)
				{
					const std::uint32_t index = cellItems[at];
					const Item& other = items[index];
					if ((other.layer & mask) == 0 || lastSeen[index] == stamp) continue;
					lastSeen[index] = stamp;
					++stats.tests;
					if (Overlaps(shape, other.shape))
					{
						++stats.hits;
						found.push_back(index);
					}
				}
			}
		}
		std::sort(found.begin(), found.end()); // the contract: list order, whatever order the cells gave
	}
} // namespace engine::collision
