#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <cstdint>
#include <span>

#include "collision/shapes.hpp"

// Overlap queries over a list of colliders, by testing them directly. This is the right tool when one side of the
// query is small (the player against thousands of bullets): it needs no build step. See docs/collision.md.
namespace engine::collision
{
	// One thing that can be hit: its shape, the layer it is on, and the caller's own id for it (an entity id, a slot).
	struct Item
	{
		Shape shape;
		LayerMask layer = 0; // normally one bit
		std::uint32_t id = 0;
	};

	// Counts what a query did, so a game can show or log it.
	struct QueryStats
	{
		std::size_t tests = 0; // shape tests made
		std::size_t hits = 0;  // of those, overlaps
	};

	// Calls hit(const Item&) for every item on a layer in `mask` that overlaps `shape`, in list order.
	template <typename Hit>
	void ForEachOverlapWith(std::span<const Item> items, const Shape& shape, LayerMask mask, QueryStats& stats,
	                        Hit&& hit)
	{
		for (const Item& item : items)
		{
			if ((item.layer & mask) == 0) continue;
			++stats.tests;
			if (Overlaps(shape, item.shape))
			{
				++stats.hits;
				hit(item);
			}
		}
	}

	// Every overlapping pair with a on a layer in maskA and b on a layer in maskB: hit(a, b). Items are visited in
	// list order, A outermost and B inner, so the order of reports is the same on every run. The A side is walked and
	// every B tested, so put the small group in maskA. An item is never paired with itself, and when the masks share
	// a layer a pair inside it is reported once, the earlier item first.
	template <typename Hit>
	void ForEachOverlap(std::span<const Item> items, LayerMask maskA, LayerMask maskB, QueryStats& stats, Hit&& hit)
	{
		const bool shared = (maskA & maskB) != 0;
		for (std::size_t i = 0; i < items.size(); ++i)
		{
			const Item& a = items[i];
			if ((a.layer & maskA) == 0) continue;
			for (std::size_t j = 0; j < items.size(); ++j)
			{
				const Item& b = items[j];
				if (i == j || (b.layer & maskB) == 0) continue;
				if (shared && (b.layer & maskA) != 0 && (a.layer & maskB) != 0 && j < i) continue;
				++stats.tests;
				if (Overlaps(a.shape, b.shape))
				{
					++stats.hits;
					hit(a, b);
				}
			}
		}
	}
} // namespace engine::collision
