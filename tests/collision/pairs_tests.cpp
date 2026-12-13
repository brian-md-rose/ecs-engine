#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <vector>

#include "collision/pairs.hpp"

namespace
{
	using namespace engine::collision;

	constexpr LayerMask kPlayer = Layer(0);
	constexpr LayerMask kEnemy = Layer(1);
	constexpr LayerMask kBullet = Layer(2);

	Item Circle2(float x, float y, float r, LayerMask layer, std::uint32_t id)
	{
		return {Shape::OfCircle({x, y, r}), layer, id};
	}
} // namespace

TEST_CASE("A query reports overlapping items on the wanted layers in list order", "[collision]")
{
	const std::vector<Item> items = {
	    Circle2(0, 0, 5, kEnemy, 10),  // hit
	    Circle2(3, 0, 5, kBullet, 11), // overlaps, wrong layer
	    Circle2(40, 0, 5, kEnemy, 12), // far
	    {Shape::OfBox({-2, -2, 4, 4}), kEnemy, 13} // hit, a box
	};
	QueryStats stats;
	std::vector<std::uint32_t> found;
	ForEachOverlapWith(items, Shape::OfCircle({1, 0, 2}), kEnemy, stats, [&](const Item& item) { found.push_back(item.id); });
	CHECK(found == std::vector<std::uint32_t>{10, 13});
	CHECK(stats.tests == 3); // the bullet is skipped by its layer before any test
	CHECK(stats.hits == 2);
}

TEST_CASE("Pairs are reported with A on its layers and B on its layers", "[collision]")
{
	const std::vector<Item> items = {
	    Circle2(0, 0, 3, kPlayer, 1),
	    Circle2(2, 0, 3, kBullet, 2),  // hits the player
	    Circle2(50, 0, 3, kBullet, 3), // far
	    Circle2(4, 0, 3, kEnemy, 4),   // overlaps the bullet, not on the player's query
	};
	QueryStats stats;
	std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
	ForEachOverlap(items, kPlayer, kBullet, stats, [&](const Item& a, const Item& b) { pairs.emplace_back(a.id, b.id); });
	CHECK(pairs == std::vector<std::pair<std::uint32_t, std::uint32_t>>{{1, 2}});
	CHECK(stats.tests == 2); // one A against two Bs
}

TEST_CASE("A layer that is on both sides reports each pair once", "[collision]")
{
	const std::vector<Item> items = {
	    Circle2(0, 0, 3, kEnemy, 1),
	    Circle2(2, 0, 3, kEnemy, 2),
	    Circle2(4, 0, 3, kEnemy, 3),
	};
	QueryStats stats;
	std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
	ForEachOverlap(items, kEnemy, kEnemy, stats, [&](const Item& a, const Item& b) { pairs.emplace_back(a.id, b.id); });
	// 1-2 and 2-3 touch within reach, 1-3 are 4 apart with radii 3 + 3, so they overlap too. Earlier item first.
	CHECK(pairs == std::vector<std::pair<std::uint32_t, std::uint32_t>>{{1, 2}, {1, 3}, {2, 3}});
}

TEST_CASE("The pair order is the same on every call", "[collision]")
{
	std::vector<Item> items;
	for (std::uint32_t i = 0; i < 30; ++i)
	{
		items.push_back(Circle2(static_cast<float>(i % 6) * 4.0F, static_cast<float>(i / 6) * 4.0F, 3, kEnemy, i));
	}
	const auto run = [&] {
		QueryStats stats;
		std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
		ForEachOverlap(items, kEnemy, kEnemy, stats, [&](const Item& a, const Item& b) { pairs.emplace_back(a.id, b.id); });
		return pairs;
	};
	const auto first = run();
	CHECK_FALSE(first.empty());
	CHECK(run() == first);
	for (const auto& [a, b] : first) CHECK(a < b); // earlier item first
}

TEST_CASE("Different masks with nothing in common pair each item with the other group only", "[collision]")
{
	const std::vector<Item> items = {
	    Circle2(0, 0, 3, kPlayer, 1),
	    Circle2(1, 0, 3, kPlayer, 2), // overlaps the other player item, but the same group
	};
	QueryStats stats;
	int count = 0;
	ForEachOverlap(items, kPlayer, kEnemy, stats, [&](const Item&, const Item&) { ++count; });
	CHECK(count == 0);
	CHECK(stats.tests == 0);
}
