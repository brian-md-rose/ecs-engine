#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "collision/grid.hpp"

namespace
{
	using namespace engine::collision;
	using Pair = std::pair<std::uint32_t, std::uint32_t>;

	constexpr LayerMask kPlayer = Layer(0);
	constexpr LayerMask kEnemy = Layer(1);
	constexpr LayerMask kBullet = Layer(2);

	// A small deterministic generator, so the tests do not depend on the platform's random numbers.
	struct Lcg
	{
		std::uint32_t state = 12345;
		float Next(float low, float high)
		{
			state = state * 1664525U + 1013904223U;
			return low + (high - low) * (static_cast<float>(state >> 8) / 16777216.0F);
		}
	};

	std::vector<Item> Scatter(std::size_t count, float spread)
	{
		Lcg random;
		std::vector<Item> items;
		for (std::size_t i = 0; i < count; ++i)
		{
			const float x = random.Next(-spread * 0.1F, spread * 1.1F); // some fall outside the grid area
			const float y = random.Next(-spread * 0.1F, spread * 1.1F);
			const LayerMask layer = i % 3 == 0 ? kEnemy : (i % 3 == 1 ? kBullet : kPlayer);
			const auto id = static_cast<std::uint32_t>(i);
			if (i % 2 == 0)
				items.push_back({Shape::OfCircle({x, y, random.Next(1.0F, 9.0F)}), layer, id});
			else
				items.push_back({Shape::OfBox({x, y, random.Next(2.0F, 14.0F), random.Next(2.0F, 14.0F)}), layer, id});
		}
		return items;
	}

	UniformGrid Built(const std::vector<Item>& items, float spread, float cell)
	{
		UniformGrid grid;
		grid.Configure(0, 0, spread, spread, cell);
		for (const Item& item : items) grid.Insert(item);
		grid.Build();
		return grid;
	}

	std::vector<Pair> Pairs(UniformGrid& grid, LayerMask a, LayerMask b, QueryStats& stats)
	{
		std::vector<Pair> pairs;
		grid.ForEachOverlap(a, b, stats, [&](const Item& x, const Item& y) { pairs.emplace_back(x.id, y.id); });
		return pairs;
	}

	std::vector<Pair> DirectPairs(const std::vector<Item>& items, LayerMask a, LayerMask b, QueryStats& stats)
	{
		std::vector<Pair> pairs;
		ForEachOverlap(items, a, b, stats, [&](const Item& x, const Item& y) { pairs.emplace_back(x.id, y.id); });
		return pairs;
	}
} // namespace

TEST_CASE("The grid reports the same pairs in the same order as testing directly", "[collision][grid]")
{
	const std::vector<Item> items = Scatter(400, 300.0F);
	UniformGrid grid = Built(items, 300.0F, 24.0F);
	QueryStats gridStats;
	QueryStats directStats;

	for (const auto& [a, b] : {std::pair{kBullet, kEnemy}, std::pair{kEnemy, kEnemy}, std::pair{kEnemy | kBullet, kPlayer},
	                           std::pair{kPlayer, kEnemy | kBullet | kPlayer}})
	{
		const auto fromGrid = Pairs(grid, a, b, gridStats);
		const auto direct = DirectPairs(items, a, b, directStats);
		CHECK_FALSE(direct.empty());
		CHECK(fromGrid == direct);
	}
	CHECK(gridStats.tests < directStats.tests); // the point of a grid

	// With nothing shared between the two sides, both count exactly the pairs that were reported.
	QueryStats separateGrid;
	QueryStats separateDirect;
	CHECK(Pairs(grid, kBullet, kEnemy, separateGrid) == DirectPairs(items, kBullet, kEnemy, separateDirect));
	CHECK(separateGrid.hits == separateDirect.hits);
}

TEST_CASE("A point query matches testing directly, shapes outside the area included", "[collision][grid]")
{
	const std::vector<Item> items = Scatter(300, 200.0F);
	UniformGrid grid = Built(items, 200.0F, 20.0F);
	Lcg random;
	for (int q = 0; q < 60; ++q)
	{
		const Shape shape = Shape::OfCircle({random.Next(-30, 230), random.Next(-30, 230), random.Next(1, 25)});
		QueryStats a;
		QueryStats b;
		std::vector<std::uint32_t> fromGrid;
		std::vector<std::uint32_t> direct;
		grid.ForEachOverlapWith(shape, kEnemy | kBullet, a, [&](const Item& item) { fromGrid.push_back(item.id); });
		ForEachOverlapWith(items, shape, kEnemy | kBullet, b, [&](const Item& item) { direct.push_back(item.id); });
		CHECK(fromGrid == direct);
	}
}

TEST_CASE("A big shape covering many cells is reported once", "[collision][grid]")
{
	std::vector<Item> items = {{Shape::OfBox({0, 0, 100, 100}), kEnemy, 1}, {Shape::OfCircle({50, 50, 4}), kBullet, 2}};
	UniformGrid grid = Built(items, 100.0F, 10.0F);
	QueryStats stats;
	int hits = 0;
	grid.ForEachOverlapWith(Shape::OfBox({0, 0, 100, 100}), kEnemy | kBullet, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 2);
	CHECK(grid.CellEntries() >= 100); // the box alone is in all 100 cells
}

TEST_CASE("Queries before Build find nothing, and Clear starts over", "[collision][grid]")
{
	UniformGrid grid;
	grid.Configure(0, 0, 100, 100, 10);
	grid.Insert({Shape::OfCircle({5, 5, 3}), kEnemy, 1});
	QueryStats stats;
	int hits = 0;
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 0);
	grid.Build();
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 1);
	grid.Clear();
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 1); // cleared: not built until Build is called again
	grid.Insert({Shape::OfCircle({95, 95, 3}), kEnemy, 2});
	grid.Build();
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 1);
}

TEST_CASE("Shapes with odd coordinates cannot break the grid", "[collision][grid]")
{
	constexpr float inf = std::numeric_limits<float>::infinity();
	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	UniformGrid grid;
	grid.Configure(0, 0, 100, 100, 10);
	grid.Insert({Shape::OfCircle({inf, 5, 3}), kEnemy, 1});
	grid.Insert({Shape::OfCircle({nan, nan, 3}), kEnemy, 2});
	grid.Insert({Shape::OfCircle({-1e30F, 1e30F, 3}), kEnemy, 3});
	grid.Insert({Shape::OfCircle({50, 50, 3}), kEnemy, 4});
	grid.Build();
	QueryStats stats;
	std::vector<std::uint32_t> found;
	grid.ForEachOverlapWith(Shape::OfCircle({50, 50, 1}), kEnemy, stats, [&](const Item& item) { found.push_back(item.id); });
	CHECK(found == std::vector<std::uint32_t>{4});
}

TEST_CASE("A grid with a zero-sized area still works", "[collision][grid]")
{
	UniformGrid grid;
	grid.Configure(0, 0, 0, 0, 0); // one cell, the cell size is raised to 1
	grid.Insert({Shape::OfCircle({0, 0, 5}), kEnemy, 1});
	grid.Insert({Shape::OfCircle({2, 0, 5}), kBullet, 2});
	grid.Build();
	QueryStats stats;
	CHECK(Pairs(grid, kBullet, kEnemy, stats) == std::vector<Pair>{{2, 1}});
}

TEST_CASE("A huge, infinite or NaN area does not break Configure", "[collision][grid]")
{
	constexpr float inf = std::numeric_limits<float>::infinity();
	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	for (const float size : {1e30F, inf, nan, -5.0F})
	{
		UniformGrid grid;
		grid.Configure(0, 0, size, size, 0.001F);
		grid.Insert({Shape::OfCircle({50, 50, 3}), kEnemy, 1});
		grid.Insert({Shape::OfCircle({52, 50, 3}), kBullet, 2});
		grid.Build();
		QueryStats stats;
		CHECK(Pairs(grid, kBullet, kEnemy, stats) == std::vector<Pair>{{2, 1}});
	}
	UniformGrid nanCell;
	nanCell.Configure(0, 0, 100, 100, nan);
	CHECK(nanCell.CellSize() == 1.0F);
}

TEST_CASE("Configure again after Build changes the area and clears the build", "[collision][grid]")
{
	UniformGrid grid;
	grid.Configure(0, 0, 100, 100, 10);
	grid.Insert({Shape::OfCircle({5, 5, 3}), kEnemy, 1});
	grid.Build();
	grid.Configure(0, 0, 400, 400, 20);
	QueryStats stats;
	int hits = 0;
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 0); // not built for the new area yet
	grid.Build();
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item&) { ++hits; });
	CHECK(hits == 1);
	CHECK(grid.CellSize() == 20.0F);
}

TEST_CASE("Inserting after Build means queries find nothing until Build is called again", "[collision][grid]")
{
	UniformGrid grid;
	grid.Configure(0, 0, 100, 100, 10);
	grid.Insert({Shape::OfCircle({5, 5, 3}), kEnemy, 1});
	grid.Build();
	grid.Insert({Shape::OfCircle({6, 5, 3}), kEnemy, 2});
	QueryStats stats;
	std::vector<std::uint32_t> found;
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item& item) { found.push_back(item.id); });
	CHECK(found.empty());
	grid.Build();
	grid.ForEachOverlapWith(Shape::OfCircle({5, 5, 3}), kEnemy, stats, [&](const Item& item) { found.push_back(item.id); });
	CHECK(found == std::vector<std::uint32_t>{1, 2});
}

TEST_CASE("Two shapes far outside a small area still find each other", "[collision][grid]")
{
	UniformGrid grid;
	grid.Configure(0, 0, 100, 100, 10);
	grid.Insert({Shape::OfCircle({5000, 5000, 3}), kEnemy, 1});
	grid.Insert({Shape::OfCircle({5002, 5000, 3}), kBullet, 2});
	grid.Insert({Shape::OfCircle({-5000, 5000, 3}), kBullet, 3});
	grid.Build();
	QueryStats stats;
	CHECK(Pairs(grid, kBullet, kEnemy, stats) == std::vector<Pair>{{2, 1}});
}
