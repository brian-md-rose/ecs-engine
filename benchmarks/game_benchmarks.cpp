// Benchmarks for what a game does every frame beyond the ECS itself: collision queries, moving bodies through a tile
// map, building the draw batch, and spawning and destroying things through the command buffer. These give the numbers
// the stress plan's pass lines are set from. Build and run as described in ecs_benchmarks.cpp, e.g.
//
//     ./build/ninja-bench/benchmarks/engine_benchmarks "[collision]"
//
// Groups: [collision], [mover], [draw], [spawn].

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "collision/grid.hpp"
#include "collision/mover.hpp"
#include "collision/pairs.hpp"
#include "collision/shapes.hpp"
#include "collision/tileshapes.hpp"
#include "ecs/commandbuffer.hpp"
#include "ecs/registry.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/shape.hpp"
#include "graphics/sprite.hpp"
#include "graphics/transform.hpp"

namespace
{
	namespace col = engine::collision;
	using engine::ecs::Entity;
	using engine::ecs::Registry;

	std::string Label(const char* what, std::size_t count)
	{
		if (count < 1000) return std::string(what) + " " + std::to_string(count);
		return std::string(what) + " " + std::to_string(count / 1000) + "k";
	}

	// A cheap repeatable spread of positions in [0, extent): not random, so every run does the same work.
	float Spread(std::size_t index, std::size_t salt, float extent)
	{
		const std::uint64_t mixed = (index + 1) * 2654435761ULL + salt * 40503ULL;
		return static_cast<float>(mixed % 10007ULL) / 10007.0F * extent;
	}

	std::vector<col::Item> Bullets(std::size_t count, float width, float height)
	{
		std::vector<col::Item> items;
		items.reserve(count);
		for (std::size_t i = 0; i < count; ++i)
		{
			items.push_back({col::Shape::OfCircle({Spread(i, 1, width), Spread(i, 2, height), 2.0F}), col::Layer(1),
			                 static_cast<std::uint32_t>(i)});
		}
		return items;
	}
} // namespace

TEST_CASE("Collision: one player against many bullets", "[benchmark][collision]")
{
	for (const std::size_t count : {1'000U, 10'000U, 20'000U})
	{
		std::vector<col::Item> items = Bullets(count, 640.0F, 360.0F);
		const col::Shape player = col::Shape::OfCircle({320.0F, 180.0F, 6.0F});
		BENCHMARK(Label("brute one-vs-many", count))
		{
			col::QueryStats stats;
			std::size_t hits = 0;
			col::ForEachOverlapWith(items, player, col::Layer(1), stats, [&](const col::Item&) { ++hits; });
			return hits;
		};
		col::UniformGrid grid;
		BENCHMARK(Label("grid build+one-vs-many", count))
		{
			grid.Configure(0.0F, 0.0F, 640.0F, 360.0F, 16.0F);
			grid.Clear();
			for (const col::Item& item : items) grid.Insert(item);
			grid.Build();
			col::QueryStats stats;
			std::size_t hits = 0;
			grid.ForEachOverlapWith(player, col::Layer(1), stats, [&](const col::Item&) { ++hits; });
			return hits;
		};
	}
}

TEST_CASE("Collision: many bullets against many enemies", "[benchmark][collision]")
{
	for (const std::size_t count : {1'000U, 10'000U})
	{
		const std::size_t enemies = count / 10;
		std::vector<col::Item> items = Bullets(count, 640.0F, 360.0F);
		for (std::size_t i = 0; i < enemies; ++i)
		{
			items.push_back({col::Shape::OfCircle({Spread(i, 3, 640.0F), Spread(i, 4, 360.0F), 8.0F}), col::Layer(2),
			                 static_cast<std::uint32_t>(count + i)});
		}
		BENCHMARK(Label("brute pairs", count))
		{
			col::QueryStats stats;
			std::size_t hits = 0;
			col::ForEachOverlap(items, col::Layer(2), col::Layer(1), stats, [&](const col::Item&, const col::Item&) { ++hits; });
			return hits;
		};
		col::UniformGrid grid;
		BENCHMARK(Label("grid build+pairs", count))
		{
			grid.Configure(0.0F, 0.0F, 640.0F, 360.0F, 16.0F);
			grid.Clear();
			for (const col::Item& item : items) grid.Insert(item);
			grid.Build();
			col::QueryStats stats;
			std::size_t hits = 0;
			grid.ForEachOverlap(col::Layer(2), col::Layer(1), stats, [&](const col::Item&, const col::Item&) { ++hits; });
			return hits;
		};
	}
}

TEST_CASE("Mover: bodies walking and falling through a big tile map", "[benchmark][mover]")
{
	// A 1000 x 100 map of 18 px tiles: a floor, and a few blocks and slopes to run into.
	constexpr int kColumns = 1000;
	constexpr int kRows = 100;
	col::TileGrid grid(kColumns, kRows, 18);
	for (int x = 0; x < kColumns; ++x) grid.Set(x, kRows - 1, col::Shapes::Solid());
	for (int x = 5; x < kColumns - 5; x += 7)
	{
		grid.Set(x, kRows - 2, col::Shapes::Solid());
		grid.Set(x + 1, kRows - 2, col::Shapes::Slope(0, 18));
	}
	const col::Scene scene{&grid, {}, nullptr};
	col::MoveOptions options;
	options.stepUp = 1;
	options.snapDown = 2;
	for (const std::size_t count : {100U, 1'000U})
	{
		std::vector<col::Body> start(count);
		for (std::size_t i = 0; i < count; ++i)
		{
			start[i].box = {static_cast<int>(Spread(i, 5, 16000.0F)), 18 * (kRows - 3), 12, 16};
		}
		std::vector<col::Body> bodies;
		BENCHMARK(Label("MoveX+MoveY bodies", count))
		{
			bodies = start; // every run starts from the same place, so every run does the same work
			int contacts = 0;
			for (std::size_t i = 0; i < count; ++i)
			{
				col::Body& body = bodies[i];
				const float direction = (i % 2 == 0) ? 1.5F : -1.5F;
				contacts += col::MoveX(body, direction, scene, options).right ? 1 : 0;
				contacts += col::MoveY(body, 2.0F, scene, options).down ? 1 : 0;
			}
			return contacts;
		};
	}
}

TEST_CASE("Draw: building the batch for many things on screen", "[benchmark][draw]")
{
	engine::graphics::BatchSettings settings;
	settings.camera = {.logicalWidth = 640, .logicalHeight = 360};
	settings.atlasWidth = 64;
	settings.atlasHeight = 64;
	settings.solid = {0, 0, 1, 1};
	for (const std::size_t count : {1'000U, 5'000U, 10'000U, 20'000U})
	{
		Registry registry;
		for (std::size_t i = 0; i < count; ++i)
		{
			const Entity entity = registry.Create();
			registry.Add<engine::graphics::Transform>(
			    entity, engine::graphics::Transform{.position = {Spread(i, 6, 600.0F), Spread(i, 7, 330.0F)}});
			registry.Add<engine::graphics::Sprite>(entity, engine::graphics::Sprite{.source = {8, 8, 8, 8}});
		}
		engine::graphics::DrawBatch sprites;
		BENCHMARK(Label("Build sprites", count))
		{
			sprites.Build(registry, settings);
			return sprites.Vertices().size();
		};

		Registry circles;
		for (std::size_t i = 0; i < count; ++i)
		{
			const Entity entity = circles.Create();
			circles.Add<engine::graphics::Transform>(
			    entity, engine::graphics::Transform{.position = {Spread(i, 8, 600.0F), Spread(i, 9, 330.0F)}});
			circles.Add<engine::graphics::Shape>(
			    entity, engine::graphics::Shape{.kind = engine::graphics::ShapeKind::Circle, .radius = 3.0F});
		}
		engine::graphics::DrawBatch circleBatch;
		BENCHMARK(Label("Build small circles", count))
		{
			circleBatch.Build(circles, settings);
			return circleBatch.Vertices().size();
		};
	}
}

TEST_CASE("Spawn: creating and destroying through the command buffer", "[benchmark][spawn]")
{
	for (const std::size_t count : {1'000U, 10'000U})
	{
		Registry registry;
		engine::ecs::CommandBuffer commands;
		BENCHMARK(Label("create+destroy 2 comps", count))
		{
			std::vector<Entity> made;
			made.reserve(count);
			for (std::size_t i = 0; i < count; ++i)
			{
				const Entity entity = registry.Create();
				commands.Add<engine::graphics::Transform>(entity);
				commands.Add<engine::graphics::Sprite>(entity);
				made.push_back(entity);
			}
			commands.Apply(registry);
			for (const Entity entity : made) commands.Destroy(entity);
			commands.Apply(registry);
			return registry.EntityCount();
		};
	}
}
