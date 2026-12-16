#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "collision/pairs.hpp"

// A uniform grid broad phase, for many-against-many overlap queries. See docs/collision.md.
namespace engine::collision
{
	// Rebuilt from scratch every update: Clear(), Insert() every collider, Build(), then query. For fast, short-lived
	// things (bullets) a rebuild is cheaper than tracking moves. After warm-up nothing allocates: the vectors keep
	// their capacity.
	//
	// It has the same contract as ForEachOverlap and ForEachOverlapWith in pairs.hpp, including the order of reports
	// (the B items of each A come in list order), so the two can be swapped and a game's results do not change. The
	// grid wins when many things are tested against many; for one small group against many (the player against
	// thousands of bullets) testing directly is faster, because the build costs more than the few tests it saves.
	class UniformGrid
	{
		// The most cells along one side, so columns * rows and every cell index fit an int.
		static constexpr int kMaxCellsAcross = 2048;

		float originX = 0;
		float originY = 0;
		float cellSize = 16;
		int columns = 1;
		int rows = 1;

		std::vector<Item> items;
		std::vector<std::size_t> cellStart; // columns * rows + 1 offsets into cellItems (a counting sort; size_t so items x cells covered cannot wrap)
		std::vector<std::uint32_t> cellItems; // item indices grouped by cell, each cell in list order
		std::vector<std::size_t> cursor;    // scratch for Build
		std::vector<std::uint32_t> lastSeen;  // per item: the query stamp that last looked at it (no double reports)
		std::vector<std::uint32_t> found;     // scratch: the matches of one query, sorted into list order
		std::uint32_t stamp = 0;
		bool built = false;

		struct CellRange
		{
			int x0, y0, x1, y1;
		};
		[[nodiscard]] CellRange Cover(const Box& bounds) const noexcept;
		[[nodiscard]] std::size_t CellIndex(int cx, int cy) const noexcept
		{
			return static_cast<std::size_t>(cy) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(cx);
		}
		// Fills `found` with the indices of the items on a layer in mask that overlap shape, in list order.
		void Collect(const Shape& shape, LayerMask mask, QueryStats& stats);

	public:
		// The area the grid covers and the size of a cell (a few times the size of a typical collider is a good
		// start). Items outside the area are clamped to its edge cells, so they are still found. Call it before the
		// first Build, and again to change the area.
		void Configure(float x, float y, float width, float height, float cell);
		[[nodiscard]] float CellSize() const noexcept { return cellSize; }

		void Clear() noexcept;
		void Insert(const Item& item)
		{
			items.push_back(item);
			built = false; // the cell lists no longer cover every item: queries find nothing until the next Build
		}
		// Sorts the inserted items into cells. Queries before the first Build find nothing.
		void Build();

		[[nodiscard]] std::span<const Item> Items() const noexcept { return items; }
		[[nodiscard]] std::size_t CellEntries() const noexcept { return cellItems.size(); } // items x cells each covers

		// Calls hit(const Item&) once for every item on a layer in mask that overlaps shape, in list order.
		template <typename Hit> void ForEachOverlapWith(const Shape& shape, LayerMask mask, QueryStats& stats, Hit&& hit)
		{
			Collect(shape, mask, stats);
			for (const std::uint32_t index : found) hit(items[index]);
		}

		// (QueryStats counts what the queries found. When the two masks share a layer, a grid query also finds the
		// mirrored half of each pair before it is skipped, so its hits can exceed the direct version's; the pairs
		// reported are the same.)
		// Every overlapping pair with a on a layer in maskA and b on a layer in maskB: hit(a, b). The same pairs in
		// the same order as collision::ForEachOverlap over Items(). Put the smaller group in maskA.
		template <typename Hit> void ForEachOverlap(LayerMask maskA, LayerMask maskB, QueryStats& stats, Hit&& hit)
		{
			const bool shared = (maskA & maskB) != 0;
			for (std::uint32_t i = 0; i < items.size(); ++i)
			{
				const Item& a = items[i];
				if ((a.layer & maskA) == 0) continue;
				Collect(a.shape, maskB, stats);
				// `found` is reused by the next A, so a hit callback must not query this grid itself.
				for (const std::uint32_t j : found)
				{
					if (j == i) continue;
					const Item& b = items[j];
					if (shared && (b.layer & maskA) != 0 && (a.layer & maskB) != 0 && j < i) continue;
					hit(a, b);
				}
			}
		}
	};
} // namespace engine::collision
