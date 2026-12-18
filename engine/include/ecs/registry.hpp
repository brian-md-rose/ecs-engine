#pragma once
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/assert.hpp"
#include "ecs/component.hpp"
#include "ecs/componentpool.hpp"

namespace engine::ecs
{
	// A filter for Registry::Each: leave out the entities that have any of Ts. Written with the
	// Without variable below, as Each<Enemy>(Without<Frightened>, ...).
	template <Component... Ts> struct Exclude
	{
	};

	template <Component... Ts> inline constexpr Exclude<Ts...> Without{};

	// A term for Registry::Each that may be missing: Each<Position, Optional<Velocity>>(...) visits every entity with a
	// Position, and the callback gets a Velocity* that is null where the entity has none. The first term of an Each must
	// be a required component (the lookup is driven by the required ones), and an Optional term never narrows the
	// query or creates a pool.
	template <Component T> struct Optional
	{
	};

	namespace detail
	{
		template <typename T> struct QueryTerm
		{
			static constexpr bool kOptional = false;
			using Component = T;
			using Argument = T&;
		};
		template <typename T> struct QueryTerm<Optional<T>>
		{
			static constexpr bool kOptional = true;
			using Component = T;
			using Argument = T*;
		};
	} // namespace detail

	class Registry
	{
		std::vector<std::uint32_t> generations;
		std::vector<std::uint32_t> freeEntities;
		std::unordered_map<std::type_index, std::unique_ptr<IComponentPool>> pools;

		// Number of Each() calls currently running (they can nest). While it is non-zero,
		// structural changes (Add/Remove/Destroy) would invalidate the loop, so they abort.
		// The count is a single increment per Each() call, and the check is on in every build (ENGINE_VERIFY).
		std::uint32_t iterationDepth = 0;

		// Increments iterationDepth for the lifetime of an Each() call, and decrements it
		// again even if the callback throws.
		class IterationScope
		{
			std::uint32_t& depth;

		public:
			explicit IterationScope(std::uint32_t& d) noexcept : depth(d) { ++depth; }
			~IterationScope() { --depth; }
			IterationScope(const IterationScope&) = delete;
			IterationScope& operator=(const IterationScope&) = delete;
		};

		void AssertNotIterating() const
		{
			ENGINE_VERIFY(iterationDepth == 0,
			              "structural change during Registry::Each or a component hook; record it in a CommandBuffer "
			              "instead");
		}

		template <Component T> ComponentPool<T>& Pool()
		{
			auto& p = pools[typeid(T)];
			if (!p) p = std::make_unique<ComponentPool<T>>();
			return static_cast<ComponentPool<T>&>(*p);
		}

		template <Component T> ComponentPool<T>* FindPool()
		{
			const auto it = pools.find(std::type_index(typeid(T)));
			if (it == pools.end())
			{
				return nullptr;
			}
			// Safe: the entry for typeid(T) is only ever created by Pool<T>() as a ComponentPool<T>.
			return static_cast<ComponentPool<T>*>(it->second.get());
		}

		template <Component T> const ComponentPool<T>* FindPool() const
		{
			const auto it = pools.find(std::type_index(typeid(T)));
			if (it == pools.end())
			{
				return nullptr;
			}
			return static_cast<const ComponentPool<T>*>(it->second.get());
		}

	public:
		Entity Create();
		void Destroy(Entity entity);
		bool IsAlive(Entity entity) const;

		template <Component T, typename... Args> T& Add(Entity entity, Args&&... args)
		{
			AssertNotIterating();
			// Always on: a dead or null entity would leave an orphaned entry in the pool
			// (or, for Entity::Null, write out of bounds).
			ENGINE_VERIFY(IsAlive(entity), "cannot add a component to a dead or null entity");
			ComponentPool<T>& pool = Pool<T>();
			const bool added = !pool.HasComponent(entity);
			T& component = pool.Add(entity, std::forward<Args>(args)...);
			if (added && pool.HasAddHooks())
			{
				const IterationScope scope(iterationDepth);
				pool.RunAddHooks(entity);
			}
			return component;
		}

		// Removing from a dead or null entity, or one without the component, is a deliberate no-op
		// rather than an assert: a destroyed entity already has no components, so the request is
		// already satisfied, and deferred removals (CommandBuffer) can race with Destroy.
		template <Component T> void Remove(Entity entity)
		{
			AssertNotIterating();
			ComponentPool<T>* pool = FindPool<T>();
			if (pool == nullptr || !pool->HasComponent(entity)) return;
			{
				const IterationScope scope(iterationDepth);
				pool->RunRemoveHooks(entity);
			}
			pool->Remove(entity);
		}

		// Component hooks: hook(entity, component) is called just after a T is added to an entity
		// (OnAdd), or just before one is removed (OnRemove), whether by Remove, by Destroy or by a
		// CommandBuffer. They let a system set something up once, when it is needed, instead of
		// checking every update:
		//
		//     registry.OnAdd<Sprite>([&world](Entity entity, Sprite& sprite) { ... });
		//
		// A hook may read and write components and call Create(), as inside Each; structural
		// changes (Add, Remove, Destroy) assert in Debug, so record them in a CommandBuffer. When an
		// entity is destroyed, every OnRemove hook runs before any of its components go, so a hook
		// can still read the entity's other components. Hooks of one type run in the order they
		// were registered, and stay for the registry's lifetime.
		template <Component T, typename Hook> void OnAdd(Hook&& hook)
		{
			AssertNotIterating();
			Pool<T>().AddAddHook(std::forward<Hook>(hook));
		}

		template <Component T, typename Hook> void OnRemove(Hook&& hook)
		{
			AssertNotIterating();
			Pool<T>().AddRemoveHook(std::forward<Hook>(hook));
		}

		template <Component T> T& GetComponent(Entity entity)
		{
			ComponentPool<T>* pool = FindPool<T>();
			ENGINE_ASSERT(pool != nullptr && pool->HasComponent(entity), "entity does not have this component");
			return pool->GetComponent(entity);
		}

		template <Component T> const T& GetComponent(Entity entity) const
		{
			const ComponentPool<T>* pool = FindPool<T>();
			ENGINE_ASSERT(pool != nullptr && pool->HasComponent(entity), "entity does not have this component");
			return pool->GetComponent(entity);
		}

		template <Component T> T* TryGetComponent(Entity entity)
		{
			ComponentPool<T>* pool = FindPool<T>();
			return pool != nullptr && pool->HasComponent(entity) ? &pool->GetComponent(entity) : nullptr;
		}

		template <Component T> const T* TryGetComponent(Entity entity) const
		{
			const ComponentPool<T>* pool = FindPool<T>();
			return pool != nullptr && pool->HasComponent(entity) ? &pool->GetComponent(entity) : nullptr;
		}

		// The entities that have a T, in no particular order (the pool reorders when entities are removed). Valid until the
		// next structural change. For a lookup that must not depend on that order, use SceneOrderLess (ecs/stableid.hpp).
		template <Component T> std::span<const Entity> EntitiesOf() const
		{
			const ComponentPool<T>* pool = FindPool<T>();
			return pool != nullptr ? pool->Entities() : std::span<const Entity>{};
		}

		template <Component T> bool HasComponent(Entity entity) const
		{
			const ComponentPool<T>* pool = FindPool<T>();
			return pool != nullptr && pool->HasComponent(entity);
		}

		// Calls f(entity, First&, Rest&...) for every entity that has all the listed components.
		// Inside f, reading and modifying component values and calling Create() are fine;
		// Add/Remove/Destroy assert in Debug. Record those in a CommandBuffer instead.
		//
		// The loop is driven by whichever listed pool is smallest (e.g. Each<Position, Enemy>
		// walks the few enemies, not every positioned entity), so visiting order follows that
		// pool's packed order. The callback's arguments are always in the order written.
		template <Component First, typename... Rest, typename Func> void Each(Func&& f)
		{
			EachWhere<First, Rest...>(f, [](Entity)
			{
				return false;
			});
		}

		// As above, but skips every entity that has any of the Without components:
		//
		//     registry.Each<Enemy, GridMover>(Without<Frightened>, [](Entity, Enemy&, GridMover&) { ... });
		//
		// The callback gets no argument for the excluded components.
		template <Component First, typename... Rest, Component... Excluded, typename Func>
		void Each(Exclude<Excluded...>, Func&& f)
		{
			// The excluded pools are looked up once; one that doesn't exist excludes nothing.
			[&](const auto*... excluded)
			{
				EachWhere<First, Rest...>(f, [&]([[maybe_unused]] Entity entity)
				{
					return ((excluded != nullptr && excluded->HasComponent(entity)) || ...);
				});
			}(std::as_const(*this).template FindPool<Excluded>()...);
		}

	private:
		// Each, skipping the entities for which skip(entity) is true.
		template <Component First, typename... Rest, typename Func, typename Skip>
		void EachWhere(Func& f, const Skip& skip)
		{
			const IterationScope scope(iterationDepth);

			ComponentPool<First>* pool = FindPool<First>();
			if (pool == nullptr)
			{
				return;
			}

			auto& first = *pool;
			[&](auto... rest) // look up the pools once, not per entity
			{
				// A pool that does not exist is fine for an Optional term (always absent), not for a required one.
				if (!((detail::QueryTerm<Rest>::kOptional || rest != nullptr) && ...)) return;

				// Whether the entity has what the term needs, and what the callback gets for it.
				[[maybe_unused]] const auto has = [](Entity entity, auto term, const auto* termPool)
				{
					return decltype(term)::kOptional || termPool->HasComponent(entity);
				};
				[[maybe_unused]] const auto fetch = [](Entity entity, auto term, auto* termPool) -> typename decltype(term)::Argument
				{
					if constexpr (decltype(term)::kOptional)
						return termPool != nullptr && termPool->HasComponent(entity) ? &termPool->GetComponent(entity) : nullptr;
					else
						return termPool->GetComponent(entity);
				};

				const std::span<const Entity> ents = first.Entities();

				// Pick the smallest pool. Safe to hold the span: structural changes,
				// which could reallocate it, assert while iterating.
				std::span<const Entity> driver = ents;
				[[maybe_unused]] const auto consider = [&driver](bool optional, const auto* termPool)
				{
					if (!optional && termPool->Entities().size() < driver.size()) driver = termPool->Entities();
				};
				(consider(detail::QueryTerm<Rest>::kOptional, rest), ...);

				if (driver.data() == ents.data())
				{
					// First is the smallest: walk its packed data directly, no lookup per entity.
					const std::span<First> data = first.Data();
					for (std::size_t i = 0; i < ents.size(); ++i)
					{
						if ((has(ents[i], detail::QueryTerm<Rest>{}, rest) && ...) && !skip(ents[i]))
						{
							f(ents[i], data[i], fetch(ents[i], detail::QueryTerm<Rest>{}, rest)...);
						}
					}
					return;
				}

				for (const Entity entity : driver)
				{
					if (first.HasComponent(entity) && (has(entity, detail::QueryTerm<Rest>{}, rest) && ...) && !skip(entity))
					{
						f(entity, first.GetComponent(entity), fetch(entity, detail::QueryTerm<Rest>{}, rest)...);
					}
				}
			}(FindPool<typename detail::QueryTerm<Rest>::Component>()...);
		}

	public:
		// Number of component pools that exist. Diagnostic; tests use it to prove that
		// read-only queries don't create pools.
		[[nodiscard]] std::size_t PoolCount() const noexcept { return pools.size(); }

		// Every entity that is alive, in order of id.
		[[nodiscard]] std::vector<Entity> AllEntities() const;

		// How many entities are alive.
		[[nodiscard]] std::size_t EntityCount() const noexcept { return generations.size() - freeEntities.size(); }

		// How many entities have each kind of component, by name (core::TypeName), sorted by name.
		// Every component ever added is listed, at 0 once none are left. Diagnostic: the debug
		// panel shows it.
		struct ComponentCount
		{
			std::string_view name;
			std::size_t count = 0;
		};
		[[nodiscard]] std::vector<ComponentCount> ComponentCounts() const;
	};
} // namespace engine::ecs
