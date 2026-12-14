#include "luarules.hpp"

#include <cstdint>
#include <string>

#include "core/log.hpp"
#include "ecs/entity.hpp"
#include "enemysystems.hpp"
#include "events.hpp"
#include "scoring.hpp"
#include "scripting/scriptmanager.hpp"
#include "systems.hpp"

namespace game
{
	namespace
	{
		using engine::ecs::Entity;
		using engine::ecs::World;
		using engine::scripting::ScriptManager;

		// An entity as one Lua integer: generation in the high half, id in the low half.
		std::int64_t PackEntity(Entity entity)
		{
			return static_cast<std::int64_t>((std::uint64_t{entity.generation} << 32) | entity.id);
		}

		Entity UnpackEntity(std::int64_t packed)
		{
			const auto bits = static_cast<std::uint64_t>(packed);
			return Entity{static_cast<std::uint32_t>(bits & 0xFFFFFFFFu), static_cast<std::uint32_t>(bits >> 32)};
		}

		void BindGame(World& world, ScriptManager& scripts)
		{
			sol::state& lua = scripts.State().Lua();
			sol::table game = lua.create_named_table("Game");
			game["PelletPoints"] = kPelletPoints;
			game["PowerPelletPoints"] = kPowerPelletPoints;
			game.set_function("AddScore", [&world](int points)
			{
				world.resources.Get<Score>().points += points;
			});
			game.set_function("PelletsLeft", [&world]()
			{
				return PelletsLeft(world);
			});
			game.set_function("ClearLevel", [&world]()
			{
				ClearLevel(world);
			});
			game.set_function("LoseLife", [&world]()
			{
				LoseLife(world);
			});
			game.set_function("FrightenEnemies", [&world]()
			{
				FrightenEnemies(world);
			});
			game.set_function("NextEnemyPoints", [&world]()
			{
				return NextEnemyPoints(world);
			});
			game.set_function("SendEnemyHome", [&world](std::int64_t enemy)
			{
				SendEnemyHome(world, UnpackEntity(enemy));
			});
		}

		// Event handlers can't capture, so each event has its own forwarder.
		void ForwardPellet(World& world, const PelletEaten&)
		{
			world.resources.Get<ScriptManager>().Emit("PelletEaten");
		}

		void ForwardPowerPellet(World& world, const PowerPelletEaten&)
		{
			world.resources.Get<ScriptManager>().Emit("PowerPelletEaten");
		}

		void ForwardEnemyEaten(World& world, const EnemyEaten& event)
		{
			world.resources.Get<ScriptManager>().Emit("EnemyEaten", PackEntity(event.enemy));
		}

		void ForwardPlayerCaught(World& world, const PlayerCaught&)
		{
			world.resources.Get<ScriptManager>().Emit("PlayerCaught");
		}
	} // namespace

	void AddLuaRules(World& world, engine::ecs::Scheduler& scheduler, const std::filesystem::path& rulesScript)
	{
		engine::scripting::AddScripting(world, scheduler);
		ScriptManager& scripts = world.resources.Get<ScriptManager>();
		BindGame(world, scripts);

		world.events.Subscribe<PelletEaten>(ForwardPellet);
		world.events.Subscribe<PowerPelletEaten>(ForwardPowerPellet);
		world.events.Subscribe<EnemyEaten>(ForwardEnemyEaten);
		world.events.Subscribe<PlayerCaught>(ForwardPlayerCaught);

		// A missing or broken script is logged by the manager; the game then runs without rules, which shows at once.
		if (!scripts.AddGlobalScript(rulesScript.generic_string()))
			engine::core::LogError("Gameplay rules not loaded from " + rulesScript.generic_string());
	}
} // namespace game
