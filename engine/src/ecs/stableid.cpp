#include "ecs/stableid.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

#include "graphics/transform.hpp"

namespace engine::ecs
{
	namespace
	{
		void SetId(Registry& registry, const Entity entity, const std::int64_t id)
		{
			if (StableId* existing = registry.TryGetComponent<StableId>(entity)) existing->value = id;
			else registry.Add<StableId>(entity, StableId{id});
		}
	} // namespace

	Entity FindByStableId(const Registry& registry, const std::int64_t id)
	{
		if (id <= 0) return Entity::Null;
		for (const Entity entity : registry.AllEntities())
		{
			const StableId* stable = registry.TryGetComponent<StableId>(entity);
			if (stable != nullptr && stable->value == id) return entity;
		}
		return Entity::Null;
	}

	std::int64_t MaxStableId(const Registry& registry)
	{
		std::int64_t largest = 0;
		for (const Entity entity : registry.AllEntities())
		{
			const StableId* stable = registry.TryGetComponent<StableId>(entity);
			if (stable != nullptr && stable->value > largest) largest = stable->value;
		}
		return largest;
	}


	std::int64_t AssignStableId(Registry& registry, const Entity entity)
	{
		const std::int64_t id = MaxStableId(registry) + 1;
		SetId(registry, entity, id);
		return id;
	}

	std::size_t EnsureStableIds(Registry& registry, const bool addMissing)
	{
		std::int64_t next = MaxStableId(registry) + 1;
		std::unordered_set<std::int64_t> seen;
		std::vector<Entity> toChange;
		for (const Entity entity : registry.AllEntities())
		{
			const StableId* stable = registry.TryGetComponent<StableId>(entity);
			if (stable == nullptr)
			{
				if (addMissing) toChange.push_back(entity);
				continue;
			}
			if (stable->value <= 0 || !seen.insert(stable->value).second) toChange.push_back(entity);
		}
		for (const Entity entity : toChange) SetId(registry, entity, next++);
		return toChange.size();
	}

	std::size_t RenumberStableIds(Registry& registry, const std::span<const Entity> entities)
	{
		const std::unordered_set<Entity> inside(entities.begin(), entities.end());
		std::unordered_set<std::int64_t> taken;
		std::int64_t next = 1;
		for (const Entity entity : registry.AllEntities())
		{
			const StableId* stable = registry.TryGetComponent<StableId>(entity);
			if (stable == nullptr) continue;
			if (stable->value >= next) next = stable->value + 1;
			if (!inside.contains(entity)) taken.insert(stable->value);
		}
		std::size_t changed = 0;
		for (const Entity entity : entities)
		{
			const StableId* stable = registry.TryGetComponent<StableId>(entity);
			if (stable == nullptr) continue;
			if (stable->value > 0 && !taken.contains(stable->value))
			{
				taken.insert(stable->value);
				continue;
			}
			SetId(registry, entity, next);
			taken.insert(next++);
			++changed;
		}
		return changed;
	}

	bool SceneOrderLess(const Registry& registry, const Entity a, const Entity b)
	{
		const StableId* idA = registry.TryGetComponent<StableId>(a);
		const StableId* idB = registry.TryGetComponent<StableId>(b);
		const bool hasA = idA != nullptr && idA->value > 0;
		const bool hasB = idB != nullptr && idB->value > 0;
		if (hasA != hasB) return hasA;
		if (hasA && idA->value != idB->value) return idA->value < idB->value;
		// A Transform with a NaN or infinite position counts as having none, so the order stays a strict weak ordering.
		const auto placed = [&](const Entity entity) -> const graphics::Transform*
		{
			const graphics::Transform* at = registry.TryGetComponent<graphics::Transform>(entity);
			return at != nullptr && std::isfinite(at->position.x) && std::isfinite(at->position.y) ? at : nullptr;
		};
		const graphics::Transform* atA = placed(a);
		const graphics::Transform* atB = placed(b);
		if (!hasA && (atA != nullptr) != (atB != nullptr)) return atA != nullptr;
		if (!hasA && atA != nullptr)
		{
			if (atA->position.y != atB->position.y) return atA->position.y < atB->position.y;
			if (atA->position.x != atB->position.x) return atA->position.x < atB->position.x;
		}
		return a.id < b.id;
	}

	std::vector<Entity> InSceneOrder(const Registry& registry, const std::span<const Entity> entities)
	{
		std::vector<Entity> sorted(entities.begin(), entities.end());
		std::sort(sorted.begin(), sorted.end(), [&](const Entity x, const Entity y)
		{
			return SceneOrderLess(registry, x, y);
		});
		return sorted;
	}
} // namespace engine::ecs
