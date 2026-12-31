#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "components.hpp"
#include "difficulty.hpp"
#include "ecs/entity.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "enemymodes.hpp"
#include "events.hpp"
#include "gameflow.hpp"
#include "gamestate.hpp"
#include "gamestates.hpp"
#include "luarules.hpp"
#include "pickups.hpp"
#include "scoring.hpp"
#include "scripting/scriptmanager.hpp"
#include "systems.hpp"
#include "tilemap.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::FrameContext;
	using engine::ecs::Phase;
	using engine::ecs::Scheduler;
	using engine::ecs::World;
	using game::TilePosition;

	// Handlers can't capture state, so the tests' handlers record events in a resource.
	struct Seen
	{
		std::vector<TilePosition> pellets;
		std::vector<TilePosition> powerPellets;
		int caught = 0;
		int cleared = 0;
	};

	void SeePellet(World& world, const game::PelletEaten& event)
	{
		world.resources.Get<Seen>().pellets.push_back(event.tile);
	}

	void SeePowerPellet(World& world, const game::PowerPelletEaten& event)
	{
		world.resources.Get<Seen>().powerPellets.push_back(event.tile);
	}

	void SeeCaught(World& world, const game::PlayerCaught&)
	{
		++world.resources.Get<Seen>().caught;
	}

	void SeeCleared(World& world, const game::LevelCleared&)
	{
		++world.resources.Get<Seen>().cleared;
	}

	// A world with just what collision and scoring use, subscribed the way MazeGame does it.
	struct Fixture
	{
		World world;
		Scheduler scheduler;

		Fixture()
		{
			world.resources.Emplace<game::Score>();
			// What the rules touch when a power pellet starts a fright.
			world.resources.Emplace<game::ModeClock>();
			world.resources.Emplace<game::GameFlow>();
			game::AddGameStates(world, scheduler);
			world.resources.Emplace<game::DifficultyTable>(game::FallbackDifficulty());
			world.resources.Emplace<game::PickupPoints>();
			world.resources.Emplace<Seen>();
			scheduler.Add(Phase::LateUpdate, game::CollisionSystem);
			// The scoring and level-clear rules are the game's real ones, in Lua.
			game::AddLuaRules(world, scheduler, std::filesystem::path(GAME_ASSETS_DIR) / "scripts" / "rules.lua");

			world.events.Subscribe<game::PelletEaten>(SeePellet);
			world.events.Subscribe<game::PowerPelletEaten>(SeePowerPellet);
			world.events.Subscribe<game::PlayerCaught>(SeeCaught);
			world.events.Subscribe<game::LevelCleared>(SeeCleared);
		}

		Entity Player(TilePosition tile)
		{
			const Entity entity = world.registry.Create();
			world.registry.Add<game::PlayerControlled>(entity);
			world.registry.Add<game::GridMover>(entity, game::GridMover{.tile = tile});
			return entity;
		}

		Entity Enemy(TilePosition tile)
		{
			const Entity entity = world.registry.Create();
			world.registry.Add<game::Enemy>(entity);
			world.registry.Add<game::GridMover>(entity, game::GridMover{.tile = tile});
			return entity;
		}

		template <typename Tag> Entity Edible(TilePosition tile)
		{
			const Entity entity = world.registry.Create();
			world.registry.Add<Tag>(entity);
			world.registry.Add<game::OnTile>(entity, game::OnTile{.tile = tile});
			return entity;
		}

		void Run() { scheduler.Run(Phase::LateUpdate, world, FrameContext{}); }

		[[nodiscard]] Seen& Events() { return world.resources.Get<Seen>(); }
		[[nodiscard]] int Points() { return world.resources.Get<game::Score>().points; }
	};

	constexpr TilePosition kHere{.column = 2, .row = 1};
	constexpr TilePosition kThere{.column = 3, .row = 1};
} // namespace

TEST_CASE("The player eats the pellet on its tile and scores for it", "[game][collision]")
{
	Fixture f;
	f.Player(kHere);
	const Entity eaten = f.Edible<game::Pellet>(kHere);
	const Entity other = f.Edible<game::Pellet>(kThere);

	f.Run();
	CHECK_FALSE(f.world.registry.IsAlive(eaten));
	CHECK(f.world.registry.IsAlive(other));
	CHECK(f.Events().pellets == std::vector<TilePosition>{kHere});
	CHECK(f.Points() == game::kPelletPoints);
	CHECK(f.Events().cleared == 0); // one pellet is left

	f.Run(); // nothing left on this tile
	CHECK(f.Points() == game::kPelletPoints);
}

TEST_CASE("A power pellet scores more than a pellet", "[game][collision]")
{
	Fixture f;
	f.Player(kHere);
	const Entity power = f.Edible<game::PowerPellet>(kHere);
	f.Edible<game::Pellet>(kThere);

	f.Run();
	CHECK_FALSE(f.world.registry.IsAlive(power));
	CHECK(f.Events().powerPellets == std::vector<TilePosition>{kHere});
	CHECK(f.Events().pellets.empty());
	CHECK(f.Points() == game::kPowerPelletPoints);
	CHECK(game::kPowerPelletPoints > game::kPelletPoints);
}

TEST_CASE("Eating the last pellet clears the level", "[game][collision]")
{
	Fixture f;
	const Entity player = f.Player(kHere);
	f.Edible<game::Pellet>(kHere);
	f.Edible<game::PowerPellet>(kThere);

	f.Run();
	CHECK(f.Events().cleared == 0);

	f.world.registry.GetComponent<game::GridMover>(player).tile = kThere;
	f.Run();
	CHECK(f.Events().cleared == 1);
	CHECK(f.Points() == game::kPelletPoints + game::kPowerPelletPoints);

	f.Run(); // cleared once, not every update after
	CHECK(f.Events().cleared == 1);
}

TEST_CASE("An enemy on the player's tile catches it", "[game][collision]")
{
	Fixture f;
	f.Player(kHere);
	const Entity enemy = f.Enemy(kThere);

	f.Run();
	CHECK(f.Events().caught == 0);

	f.world.registry.GetComponent<game::GridMover>(enemy).tile = kHere;
	f.Run();
	CHECK(f.Events().caught == 1);
}

TEST_CASE("Without a player nothing is eaten", "[game][collision]")
{
	Fixture f;
	const Entity pellet = f.Edible<game::Pellet>(kHere);
	f.Enemy(kHere);
	f.Run();
	CHECK(f.world.registry.IsAlive(pellet));
	CHECK(f.Events().caught == 0);
}

TEST_CASE("The Game bindings ignore a stale or made-up enemy id", "[game][collision][lua]")
{
	Fixture f;
	const Entity enemy = f.Enemy(kThere);
	f.world.registry.Destroy(enemy); // its id is stale now
	auto& scripts = f.world.resources.Get<engine::scripting::ScriptManager>();
	CHECK(scripts.State().ExecuteString("Game.SendEnemyHome(" + std::to_string(enemy.id) + ")"));
	CHECK(scripts.State().ExecuteString("Game.SendEnemyHome(123456789012)"));
	CHECK(scripts.State().ExecuteString("Game.SendEnemyHome(-1)"));
	f.Run(); // and the world is still fine
}

TEST_CASE("A fruit scores but does not count towards clearing the level", "[game][collision][fruit]")
{
	Fixture f;
	f.Player(kHere);
	const Entity fruit = f.Edible<game::Fruit>(kHere);

	f.Run();
	CHECK_FALSE(f.world.registry.IsAlive(fruit));
	CHECK(f.Points() == game::kFruitPoints);
	CHECK(f.Events().cleared == 0);
}

TEST_CASE("The rules score what SetPickupPoints gives them", "[game][collision][fruit][lua]")
{
	Fixture f;
	game::SetPickupPoints(f.world, game::PickupPoints{.pellet = 7, .powerPellet = 42, .fruit = 250});
	CHECK(f.world.resources.Get<game::PickupPoints>().fruit == 250);
	f.Player(kHere);
	f.Edible<game::Fruit>(kHere);

	f.Run();
	CHECK(f.Points() == 250);
}
