#include <catch2/catch_test_macros.hpp>

#include <stdexcept>

#include "assert_guard.hpp"
#include "core/assert.hpp"
#include "ecs/componentpool.hpp"
#include "ecs/entity.hpp"

namespace
{
	struct Health
	{
		int value = 0;
	};

	using engine::ecs::ComponentPool;
	using engine::ecs::Entity;
} // namespace

TEST_CASE("ComponentPool stores and returns components", "[ecs][pool]")
{
	ComponentPool<Health> pool;
	const Entity e{3, 0};

	REQUIRE_FALSE(pool.HasComponent(e));

	pool.Add(e, 42);

	REQUIRE(pool.HasComponent(e));
	CHECK(pool.GetComponent(e).value == 42);
	CHECK(pool.Data().size() == 1);
	CHECK(pool.Entities().size() == 1);
}

TEST_CASE("ComponentPool rejects a stale generation", "[ecs][pool]")
{
	ComponentPool<Health> pool;
	pool.Add(Entity{0, 1}, 5);

	CHECK(pool.HasComponent(Entity{0, 1}));
	CHECK_FALSE(pool.HasComponent(Entity{0, 0}));
}

TEST_CASE("ComponentPool::Remove keeps the array packed", "[ecs][pool]")
{
	ComponentPool<Health> pool;
	const Entity a{0, 0};
	const Entity b{1, 0};
	const Entity c{2, 0};
	pool.Add(a, 1);
	pool.Add(b, 2);
	pool.Add(c, 3);

	SECTION("removing the last element just pops it")
	{
		pool.Remove(c);

		CHECK_FALSE(pool.HasComponent(c));
		REQUIRE(pool.Data().size() == 2);
		CHECK(pool.GetComponent(a).value == 1);
		CHECK(pool.GetComponent(b).value == 2);
	}

	SECTION("removing from the middle moves the last element into the gap")
	{
		pool.Remove(a);

		CHECK_FALSE(pool.HasComponent(a));
		REQUIRE(pool.Data().size() == 2);
		CHECK(pool.GetComponent(b).value == 2);
		CHECK(pool.GetComponent(c).value == 3);
		CHECK(pool.Entities()[0] == c);
	}

	SECTION("removing a missing entity does nothing")
	{
		pool.Remove(Entity{99, 0});

		CHECK(pool.Data().size() == 3);
	}
}

TEST_CASE("ComponentPool::Add does not allow duplicate components", "[ecs][pool]")
{
	ComponentPool<Health> pool;
	const Entity e{3, 0};

	const engine::test::AssertsThrow assertsThrow;

	Health& first = pool.Add(e, 1);

	if constexpr (engine::kAssertsEnabled)
	{
		// Debug: adding a second Health to the same entity is a programming error.
		CHECK_THROWS_AS(pool.Add(e, 2), engine::test::AssertFailure);
	}
	else
	{
		// Release: the assert is compiled out; Add falls back to returning the
		// existing component and ignores the new arguments.
		Health& second = pool.Add(e, 2);
		CHECK(&second == &first);
	}

	// Either way the original component is untouched...
	CHECK(pool.GetComponent(e).value == 1);
	CHECK(&pool.GetComponent(e) == &first);

	// ...and only one component and one entity entry are stored.
	CHECK(pool.Data().size() == 1);
	REQUIRE(pool.Entities().size() == 1);
	CHECK(pool.Entities()[0] == e);

	// Removing once fully removes it; no orphaned duplicate is left behind.
	pool.Remove(e);
	CHECK_FALSE(pool.HasComponent(e));
	CHECK(pool.Data().empty());
}

TEST_CASE("ComponentPool::GetComponent asserts when the component is missing", "[ecs][pool]")
{
	if constexpr (!engine::kAssertsEnabled)
	{
		SKIP("ENGINE_ASSERT is compiled out in this configuration");
	}

	using engine::test::AssertFailure;
	const engine::test::AssertsThrow assertsThrow;

	ComponentPool<Health> pool;
	pool.Add(Entity{1, 0}, 10);
	const ComponentPool<Health>& constPool = pool;

	CHECK_THROWS_AS(pool.GetComponent(Entity{99, 0}), AssertFailure);     // id past the end of sparse
	CHECK_THROWS_AS(pool.GetComponent(Entity{0, 0}), AssertFailure);      // id in range, no component
	CHECK_THROWS_AS(pool.GetComponent(Entity{1, 1}), AssertFailure);      // stale generation
	CHECK_THROWS_AS(constPool.GetComponent(Entity{0, 0}), AssertFailure); // const overload
	CHECK(pool.GetComponent(Entity{1, 0}).value == 10);
}

namespace
{
	// Throws from its constructor when asked, and counts move-assignments that throw on demand.
	struct Fragile
	{
		static inline bool throwOnConstruct = false;
		static inline bool throwOnMoveAssign = false;
		int value = 0;

		explicit Fragile(int v) : value(v)
		{
			if (throwOnConstruct) throw std::runtime_error("construct");
		}
		Fragile(Fragile&&) noexcept = default;
		Fragile& operator=(Fragile&& other)
		{
			if (throwOnMoveAssign) throw std::runtime_error("move");
			value = other.value;
			return *this;
		}
	};
} // namespace

TEST_CASE("ComponentPool::Add leaves the pool unchanged when the constructor throws", "[ecs][pool]")
{
	ComponentPool<Fragile> pool;
	pool.Add(Entity{0, 0}, 1);

	Fragile::throwOnConstruct = true;
	CHECK_THROWS_AS(pool.Add(Entity{5, 0}, 2), std::runtime_error);
	Fragile::throwOnConstruct = false;

	CHECK(pool.Size() == 1);
	CHECK(pool.Entities().size() == 1);
	CHECK_FALSE(pool.HasComponent(Entity{5, 0}));
	CHECK(pool.GetComponent(Entity{0, 0}).value == 1);

	// The pool still works: the failed entity can be added afterwards.
	pool.Add(Entity{5, 0}, 3);
	CHECK(pool.GetComponent(Entity{5, 0}).value == 3);
	CHECK(pool.Size() == 2);
}

TEST_CASE("ComponentPool::Remove keeps its indexes consistent when a move-assignment throws", "[ecs][pool]")
{
	ComponentPool<Fragile> pool;
	pool.Add(Entity{0, 0}, 1);
	pool.Add(Entity{1, 0}, 2);
	pool.Add(Entity{2, 0}, 3);

	Fragile::throwOnMoveAssign = true;
	CHECK_THROWS_AS(pool.Remove(Entity{0, 0}), std::runtime_error);
	Fragile::throwOnMoveAssign = false;

	// Nothing was removed and every entity still maps to its own slot.
	CHECK(pool.Size() == 3);
	CHECK(pool.HasComponent(Entity{0, 0}));
	CHECK(pool.GetComponent(Entity{1, 0}).value == 2);
	CHECK(pool.GetComponent(Entity{2, 0}).value == 3);

	pool.Remove(Entity{0, 0}); // works once moves succeed again
	CHECK(pool.Size() == 2);
	CHECK_FALSE(pool.HasComponent(Entity{0, 0}));
	CHECK(pool.GetComponent(Entity{2, 0}).value == 3);
}
