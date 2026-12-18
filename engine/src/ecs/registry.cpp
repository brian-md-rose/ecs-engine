#include "ecs/registry.hpp"

#include <algorithm>

#include "core/assert.hpp"

#include "ecs/entity.hpp"

namespace engine::ecs
{
	Entity Registry::Create()
	{
		if (!freeEntities.empty())
		{
			const std::uint32_t id = freeEntities.back();
			freeEntities.pop_back();
			return {id, generations[id]};
		}
		// The last id that fits is kNullId - 1, because kNullId is reserved for "no entity".
		ENGINE_VERIFY(generations.size() < Entity::kNullId, "entity ids exhausted (2^32 - 1 live ids)");
		generations.push_back(0);

		// Returns new Entity with an id and generation
		return {static_cast<std::uint32_t>(generations.size() - 1), 0};
	}

	void Registry::Destroy(Entity entity)
	{
		AssertNotIterating();
		if (!IsAlive(entity)) return;

		// Every OnRemove hook first, while the entity still has all its components.
		{
			const IterationScope scope(iterationDepth);
			for (auto& [type, pool] : pools)
			{
				pool->RunRemoveHooks(entity);
			}
		}
		for (auto& [type, pool] : pools)
		{
			pool->Remove(entity);
		}

		++generations[entity.id];

		freeEntities.push_back(entity.id);
	}

	std::vector<Entity> Registry::AllEntities() const
	{
		std::vector<bool> isFree(generations.size(), false);
		for (const std::uint32_t id : freeEntities)
		{
			isFree[id] = true;
		}
		std::vector<Entity> alive;
		alive.reserve(EntityCount());
		for (std::uint32_t id = 0; id < generations.size(); ++id)
		{
			if (!isFree[id]) alive.push_back({id, generations[id]});
		}
		return alive;
	}

	bool Registry::IsAlive(Entity entity) const
	{
		return entity.id < generations.size() && generations[entity.id] == entity.generation;
	}

	std::vector<Registry::ComponentCount> Registry::ComponentCounts() const
	{
		std::vector<ComponentCount> counts;
		counts.reserve(pools.size());
		for (const auto& [type, pool] : pools)
		{
			counts.push_back({.name = pool->Name(), .count = pool->Size()});
		}
		std::ranges::sort(counts, {}, &ComponentCount::name);
		return counts;
	}
} // namespace engine::ecs