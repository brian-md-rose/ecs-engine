#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <vector>

#include "core/json.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/stableid.hpp"
#include "ecs/typeregistry.hpp"
#include "graphics/transform.hpp"

using namespace engine::ecs;

TEST_CASE("FindByStableId finds the entity with that id", "[ecs][stableid]")
{
	Registry registry;
	const Entity a = registry.Create();
	const Entity b = registry.Create();
	registry.Add<StableId>(a, StableId{4});
	registry.Add<StableId>(b, StableId{9});
	CHECK(FindByStableId(registry, 9) == b);
	CHECK(FindByStableId(registry, 4) == a);
	CHECK(FindByStableId(registry, 5).IsNull());
	CHECK(FindByStableId(registry, 0).IsNull());
	CHECK(MaxStableId(registry) == 9);
}

TEST_CASE("AssignStableId hands out the next free id", "[ecs][stableid]")
{
	Registry registry;
	const Entity a = registry.Create();
	const Entity b = registry.Create();
	CHECK(AssignStableId(registry, a) == 1);
	CHECK(AssignStableId(registry, b) == 2);
	CHECK(AssignStableId(registry, a) == 3); // replaces a's id
	CHECK(FindByStableId(registry, 1).IsNull());
}

TEST_CASE("EnsureStableIds fixes zero and repeated ids and can add missing ones", "[ecs][stableid]")
{
	Registry registry;
	const Entity first = registry.Create();
	const Entity repeat = registry.Create();
	const Entity zero = registry.Create();
	const Entity none = registry.Create();
	registry.Add<StableId>(first, StableId{3});
	registry.Add<StableId>(repeat, StableId{3});
	registry.Add<StableId>(zero, StableId{0});

	CHECK(EnsureStableIds(registry) == 2);
	CHECK(registry.GetComponent<StableId>(first).value == 3); // the first holder keeps it
	CHECK(registry.GetComponent<StableId>(repeat).value != 3);
	CHECK(registry.GetComponent<StableId>(zero).value > 0);
	CHECK_FALSE(registry.HasComponent<StableId>(none));

	CHECK(EnsureStableIds(registry, true) == 1);
	CHECK(registry.HasComponent<StableId>(none));
	CHECK(EnsureStableIds(registry, true) == 0); // nothing left to change
}

TEST_CASE("RenumberStableIds changes only the copies that clash", "[ecs][stableid]")
{
	Registry registry;
	const Entity original = registry.Create();
	const Entity copy = registry.Create();
	const Entity fresh = registry.Create();
	registry.Add<StableId>(original, StableId{1});
	registry.Add<StableId>(copy, StableId{1});
	registry.Add<StableId>(fresh, StableId{50});
	const std::array<Entity, 2> pasted{copy, fresh};
	CHECK(RenumberStableIds(registry, pasted) == 1);
	CHECK(registry.GetComponent<StableId>(original).value == 1);
	CHECK(registry.GetComponent<StableId>(copy).value == 51);
	CHECK(registry.GetComponent<StableId>(fresh).value == 50);
}

TEST_CASE("A StableId survives a scene save and load, and old scenes still load", "[ecs][stableid][scene]")
{
	TypeRegistry types;
	RegisterEngineComponents(types);
	Registry registry;
	const Entity door = registry.Create();
	registry.Add<StableId>(door, StableId{42});
	const Entity plain = registry.Create();
	(void)plain;

	Issues issues;
	const engine::core::JsonValue saved = SaveScene(registry, types, issues);
	REQUIRE(issues.errors.empty());

	Registry loaded;
	const SceneLoadResult result = LoadScene(loaded, types, saved);
	REQUIRE(result.Ok());
	REQUIRE(result.entities.size() == 2);
	CHECK(FindByStableId(loaded, 42) == result.entities[0]);
	CHECK_FALSE(loaded.HasComponent<StableId>(result.entities[1])); // a scene without ids loads as before
}

TEST_CASE("SceneOrderLess: StableId, then top-left, then entity number; bad positions count as none", "[ecs][stableid][determinism]")
{
	Registry registry;
	const auto at = [&](float x, float y)
	{
		const Entity e = registry.Create();
		registry.Add<engine::graphics::Transform>(e, engine::graphics::Transform{.position = {x, y}});
		return e;
	};
	const Entity right = at(50, 10);
	const Entity left = at(5, 10);
	const Entity top = at(90, 2);
	const Entity nan = at(std::nanf(""), 0);
	const Entity bare = registry.Create();
	const Entity withId = at(500, 500);
	registry.Add<StableId>(withId, StableId{4});

	const std::vector<Entity> all{bare, nan, right, withId, left, top};
	const std::vector<Entity> sorted = InSceneOrder(registry, all);
	REQUIRE(sorted.size() == 6);
	CHECK(sorted[0] == withId); // an id beats any position
	CHECK(sorted[1] == top);
	CHECK(sorted[2] == left);
	CHECK(sorted[3] == right);
	CHECK(sorted[4] == nan); // no usable position: after the placed ones, by entity number
	CHECK(sorted[5] == bare);
	CHECK_FALSE(SceneOrderLess(registry, left, left));
	CHECK(SceneOrderLess(registry, withId, bare));
	CHECK_FALSE(SceneOrderLess(registry, bare, withId));
}
