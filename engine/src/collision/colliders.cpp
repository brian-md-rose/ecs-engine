#include "collision/colliders.hpp"

#include <algorithm>
#include <numeric>

#include "ecs/registry.hpp"

namespace engine::collision
{
	Shape WorldShape(const Collider& collider, const graphics::Transform& transform) noexcept
	{
		const float x = transform.position.x + collider.offsetX;
		const float y = transform.position.y + collider.offsetY;
		if (collider.kind == ColliderKind::Circle) return Shape::OfCircle({x, y, collider.radius});
		return Shape::OfBox({x, y, collider.width, collider.height});
	}

	void ColliderSet::Collect(ecs::Registry& registry)
	{
		items.clear();
		entities.clear();
		registry.Each<Collider, graphics::Transform>(
		    [&](ecs::Entity entity, Collider& collider, graphics::Transform& transform)
		{
			const int layer = std::clamp(collider.layer, 0, 31);
			items.push_back({WorldShape(collider, transform), Layer(static_cast<unsigned>(layer)),
			                 static_cast<std::uint32_t>(entities.size())});
			entities.push_back(entity);
		});
	}

	void ColliderSet::SortByEntity()
	{
		std::vector<std::size_t> order(items.size());
		std::iota(order.begin(), order.end(), std::size_t{0});
		std::sort(order.begin(), order.end(),
		          [&](std::size_t a, std::size_t b) { return entities[a].id < entities[b].id; });
		std::vector<Item> sortedItems;
		std::vector<ecs::Entity> sortedEntities;
		sortedItems.reserve(items.size());
		sortedEntities.reserve(items.size());
		for (const std::size_t from : order)
		{
			Item item = items[from];
			item.id = static_cast<std::uint32_t>(sortedEntities.size());
			sortedItems.push_back(item);
			sortedEntities.push_back(entities[from]);
		}
		items = std::move(sortedItems);
		entities = std::move(sortedEntities);
	}

	void ColliderSet::FillGrid(UniformGrid& grid) const
	{
		for (const Item& item : items) grid.Insert(item);
		grid.Build();
	}
} // namespace engine::collision
