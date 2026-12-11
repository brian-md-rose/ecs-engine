#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "collision/colliders.hpp"
#include "ecs/registry.hpp"

namespace
{
	using namespace engine::collision;
	using engine::ecs::Entity;
	using engine::ecs::Registry;
	using engine::graphics::Transform;

	Entity Add(Registry& registry, float x, float y, Collider collider)
	{
		const Entity entity = registry.Create();
		registry.Add<Transform>(entity, Transform{.position = {x, y}});
		registry.Add<Collider>(entity, collider);
		return entity;
	}

	Collider BoxOf(float w, float h, int layer, float ox = 0, float oy = 0)
	{
		return {ColliderKind::Box, ox, oy, w, h, 0, layer};
	}

	Collider CircleOf(float r, int layer, float ox = 0, float oy = 0)
	{
		return {ColliderKind::Circle, ox, oy, 0, 0, r, layer};
	}
} // namespace

TEST_CASE("A collider sits at the transform position plus its offset", "[collision][colliders]")
{
	Transform transform;
	transform.position = {100, 50};
	transform.rotation = 45;      // not applied
	transform.scale = {3, 3};     // not applied
	const Shape box = WorldShape(BoxOf(10, 20, 0, 2, 3), transform);
	CHECK(box.kind == Shape::Kind::Box);
	CHECK(box.box == Box{102, 53, 10, 20});
	const Shape circle = WorldShape(CircleOf(4, 0, 1, 1), transform);
	CHECK(circle.kind == Shape::Kind::Circle);
	CHECK(circle.circle == Circle{101, 51, 4});
}

TEST_CASE("Collect takes every entity with a collider and a transform", "[collision][colliders]")
{
	Registry registry;
	const Entity a = Add(registry, 0, 0, BoxOf(10, 10, 1));
	const Entity b = Add(registry, 100, 0, CircleOf(5, 2));
	const Entity noCollider = registry.Create();
	registry.Add<Transform>(noCollider, Transform{});
	const Entity noTransform = registry.Create();
	registry.Add<Collider>(noTransform, BoxOf(1, 1, 0));

	ColliderSet set;
	set.Collect(registry);
	REQUIRE(set.Size() == 2);
	std::vector<Entity> found;
	for (const Item& item : set.Items()) found.push_back(set.EntityOf(item));
	CHECK(((found[0] == a && found[1] == b) || (found[0] == b && found[1] == a)));

	registry.Destroy(a);
	set.Collect(registry); // rebuilt from scratch
	CHECK(set.Size() == 1);
	CHECK(set.EntityOf(set.Items()[0]) == b);
}

TEST_CASE("Point and pair queries report entities", "[collision][colliders]")
{
	Registry registry;
	const Entity player = Add(registry, 0, 0, CircleOf(3, 0));
	const Entity bullet = Add(registry, 2, 0, CircleOf(3, 1));
	const Entity farBullet = Add(registry, 50, 0, CircleOf(3, 1));
	const Entity wall = Add(registry, -20, -20, BoxOf(10, 10, 2));

	ColliderSet set;
	set.Collect(registry);
	QueryStats stats;
	std::vector<std::pair<Entity, Entity>> pairs;
	set.ForEachOverlap(Layer(0), Layer(1), stats, [&](Entity a, Entity b) { pairs.emplace_back(a, b); });
	REQUIRE(pairs.size() == 1);
	CHECK(pairs[0].first == player);
	CHECK(pairs[0].second == bullet);

	std::vector<Entity> near;
	set.ForEachOverlapWith(Shape::OfBox({-25, -25, 20, 20}), kAllLayers, stats, [&](Entity e) { near.push_back(e); });
	CHECK(near == std::vector<Entity>{wall});
	(void)farBullet;
}

TEST_CASE("A moved transform is seen by the next Collect", "[collision][colliders]")
{
	Registry registry;
	const Entity a = Add(registry, 0, 0, CircleOf(3, 0));
	Add(registry, 20, 0, CircleOf(3, 1));
	ColliderSet set;
	QueryStats stats;
	int hits = 0;
	set.Collect(registry);
	set.ForEachOverlap(Layer(0), Layer(1), stats, [&](Entity, Entity) { ++hits; });
	CHECK(hits == 0);
	registry.GetComponent<Transform>(a).position.x = 18;
	set.Collect(registry);
	set.ForEachOverlap(Layer(0), Layer(1), stats, [&](Entity, Entity) { ++hits; });
	CHECK(hits == 1);
}

TEST_CASE("SortByEntity orders items by entity id and keeps EntityOf right", "[collision][colliders]")
{
	Registry registry;
	std::vector<Entity> made;
	for (int i = 0; i < 6; ++i) made.push_back(Add(registry, static_cast<float>(i) * 100.0F, 0, BoxOf(5, 5, 0)));
	registry.Destroy(made[1]);
	made[1] = Add(registry, 100, 0, BoxOf(5, 5, 0)); // takes the freed id, and goes to the end of the pool
	ColliderSet set;
	set.Collect(registry);
	set.SortByEntity();
	std::uint32_t last = 0;
	bool first = true;
	for (const Item& item : set.Items())
	{
		const Entity entity = set.EntityOf(item);
		CHECK(registry.IsAlive(entity));
		CHECK(registry.GetComponent<Transform>(entity).position.x == item.shape.box.x); // item and entity agree
		if (!first) CHECK(entity.id > last);
		last = entity.id;
		first = false;
	}
}

TEST_CASE("FillGrid gives a grid with the same items", "[collision][colliders]")
{
	Registry registry;
	for (int i = 0; i < 30; ++i)
		Add(registry, static_cast<float>(i % 6) * 5.0F, static_cast<float>(i / 6) * 5.0F, CircleOf(3, i % 2));
	ColliderSet set;
	set.Collect(registry);
	set.SortByEntity();
	UniformGrid grid;
	grid.Configure(0, 0, 50, 50, 8);
	set.FillGrid(grid);
	QueryStats gridStats;
	QueryStats directStats;
	std::vector<std::pair<Entity, Entity>> fromGrid;
	std::vector<std::pair<Entity, Entity>> direct;
	grid.ForEachOverlap(Layer(0), Layer(1), gridStats,
	                    [&](const Item& a, const Item& b) { fromGrid.emplace_back(set.EntityOf(a), set.EntityOf(b)); });
	set.ForEachOverlap(Layer(0), Layer(1), directStats, [&](Entity a, Entity b) { direct.emplace_back(a, b); });
	CHECK_FALSE(direct.empty());
	CHECK(fromGrid == direct);
}

TEST_CASE("An out-of-range layer is clamped, not undefined", "[collision][colliders]")
{
	Registry registry;
	Add(registry, 0, 0, BoxOf(5, 5, 99));
	Add(registry, 0, 0, BoxOf(5, 5, -3));
	ColliderSet set;
	set.Collect(registry);
	REQUIRE(set.Size() == 2);
	CHECK(set.Items()[0].layer == Layer(31));
	CHECK(set.Items()[1].layer == Layer(0));
}

TEST_CASE("A circle with an offset goes through Collect at its world position", "[collision][colliders]")
{
	Registry registry;
	Add(registry, 100, 40, CircleOf(6, 3, 2, -4));
	ColliderSet set;
	set.Collect(registry);
	REQUIRE(set.Size() == 1);
	const Item& item = set.Items()[0];
	CHECK(item.layer == Layer(3));
	REQUIRE(item.shape.kind == Shape::Kind::Circle);
	CHECK(item.shape.circle == Circle{102, 36, 6});
}
