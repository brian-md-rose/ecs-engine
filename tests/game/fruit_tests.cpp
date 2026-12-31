#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "assets.hpp"
#include "components.hpp"
#include "ecs/entity.hpp"
#include "ecs/world.hpp"
#include "gameflow.hpp"
#include "graphics/transform.hpp"
#include "systems.hpp"
#include "tilemap.hpp"

namespace
{
	using engine::ecs::FrameContext;
	using engine::ecs::World;

	// A one-row maze: a wall, a pellet, a pellet tile with the player on it, a pellet tile already eaten, and a tile
	// that never had a pellet. The player stands on tile 2.
	struct Fixture
	{
		World world;

		Fixture()
		{
			world.resources.Emplace<game::TileMap>(std::size_t{5}, std::size_t{1},
			                                       std::vector<game::Tile>{game::Tile::Wall, game::Tile::Pellet,
			                                                               game::Tile::Pellet, game::Tile::Pellet,
			                                                               game::Tile::Empty});
			world.resources.Emplace<game::SpriteClips>();
			world.resources.Emplace<game::FruitSpawnTimer>();
			Pellet(1);
			const auto player = world.registry.Create();
			world.registry.Add<game::GridMover>(player, game::GridMover{.tile = {.column = 2, .row = 0}});
		}

		void Pellet(std::size_t column)
		{
			const auto pellet = world.registry.Create();
			world.registry.Add<game::Pellet>(pellet);
			world.registry.Add<game::OnTile>(pellet, game::OnTile{.tile = {.column = column, .row = 0}});
		}

		void Tick(double dt)
		{
			game::FruitSpawnTimerSystem(world, FrameContext{.dt = dt});
			world.commands.Apply(world.registry);
		}

		[[nodiscard]] int Fruits()
		{
			int count = 0;
			world.registry.Each<game::Fruit>([&count](engine::ecs::Entity, const game::Fruit&)
			{
				++count;
			});
			return count;
		}
	};
} // namespace

TEST_CASE("A fruit appears once the interval has passed, on the only empty tile", "[game][fruit]")
{
	Fixture f;
	f.Tick(game::kFruitSpawnInterval - 0.5);
	CHECK(f.Fruits() == 0);

	f.Tick(1.0);
	REQUIRE(f.Fruits() == 1);
	f.world.registry.Each<game::Fruit, game::OnTile>([](engine::ecs::Entity, const game::Fruit&, const game::OnTile& on)
	{
		CHECK(on.tile ==
		      game::TilePosition{
		          .column = 3,
		          .row = 0}); // only the eaten pellet tile: not the wall, the pellet, the player or the pelletless tile
	});
}

TEST_CASE("Only one fruit is out at a time, and none appears on a full maze", "[game][fruit]")
{
	Fixture f;
	f.Tick(game::kFruitSpawnInterval + 1.0);
	f.Tick(game::kFruitSpawnInterval + 1.0);
	CHECK(f.Fruits() == 1);

	Fixture full;
	full.Pellet(3);
	full.Tick(game::kFruitSpawnInterval + 1.0);
	CHECK(full.Fruits() == 0);
}
