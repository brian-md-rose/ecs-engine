#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "collision/grid.hpp"
#include "collision/pairs.hpp"
#include "collision/shapes.hpp"
#include "ecs/entity.hpp"
#include "graphics/transform.hpp"

namespace engine::ecs
{
	class Registry;
}

// The Collider component, and a snapshot of every collider in a registry that the overlap queries run over. See
// docs/collision.md.
namespace engine::collision
{
	enum class ColliderKind : std::uint8_t
	{
		Box,
		Circle
	};

	// Component: a collision shape on an entity with a Transform. It sits at the Transform's position plus (offsetX,
	// offsetY), measured the way a Shape or Sprite is drawn (position is the top-left). A box is width by height from
	// that point; a circle is centred on it, so give a circle's offset as its centre.
	//
	// The Transform's rotation and scale are not applied: a collider is the size you give it, so a sprite that is
	// stretched or turned for drawing keeps the same collision shape. (A hit circle much smaller than the picture is
	// the usual choice anyway.)
	struct Collider
	{
		ColliderKind kind = ColliderKind::Box;
		float offsetX = 0;
		float offsetY = 0;
		float width = 0;  // a box's size
		float height = 0;
		float radius = 0; // a circle's radius
		int layer = 0;    // the layer this collider is on, 0 to 31; see collision::Layer
	};

	// The collider as it is placed in the world by `transform`.
	[[nodiscard]] Shape WorldShape(const Collider& collider, const graphics::Transform& transform) noexcept;

	// A snapshot of every entity that has a Collider and a Transform, as Items the queries run over. Collect() it
	// once per update after movement, then query. Item::id is the index into the snapshot, and EntityOf maps an
	// item back to its entity. It owns its storage and reuses it, so after warm-up Collect allocates nothing.
	class ColliderSet
	{
		std::vector<Item> items;
		std::vector<ecs::Entity> entities;
		std::vector<std::size_t> order;           // scratch for SortByEntity, kept so it allocates nothing after warm-up
		std::vector<Item> sortedItems;
		std::vector<ecs::Entity> sortedEntities;

	public:
		// Rebuilds the snapshot. The items come in the registry's iteration order, which changes as entities are
		// created and destroyed; call SortByEntity afterwards when the order of reported pairs must not depend on
		// that (replays, hashes).
		void Collect(ecs::Registry& registry);
		// Puts the items in entity id order, so the same entities always give the same order of pairs.
		void SortByEntity();

		[[nodiscard]] std::span<const Item> Items() const noexcept { return items; }
		[[nodiscard]] std::size_t Size() const noexcept { return items.size(); }
		[[nodiscard]] ecs::Entity EntityOf(const Item& item) const noexcept
		{
			return item.id < entities.size() ? entities[item.id] : ecs::Entity::Null;
		}

		// Calls hit(Entity) for every collider on a layer in `mask` that overlaps `shape`.
		template <typename Hit> void ForEachOverlapWith(const Shape& shape, LayerMask mask, QueryStats& stats, Hit&& hit) const
		{
			collision::ForEachOverlapWith(items, shape, mask, stats, [&](const Item& item) { hit(EntityOf(item)); });
		}

		// Calls hit(Entity a, Entity b) for every overlapping pair, a on maskA and b on maskB (see collision::ForEachOverlap).
		template <typename Hit> void ForEachOverlap(LayerMask maskA, LayerMask maskB, QueryStats& stats, Hit&& hit) const
		{
			collision::ForEachOverlap(items, maskA, maskB, stats,
			                          [&](const Item& a, const Item& b) { hit(EntityOf(a), EntityOf(b)); });
		}

		// Puts every item in `grid` (which the caller has Configure()d and Clear()ed) and builds it; the grid's
		// queries then report the same Items, and EntityOf still maps them.
		void FillGrid(UniformGrid& grid) const;
	};
} // namespace engine::collision
