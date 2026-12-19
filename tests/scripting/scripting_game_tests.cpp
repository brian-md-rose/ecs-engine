#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/assetsource.hpp"
#include "data/localization.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "memorysource.hpp"
#include "save/worldstate.hpp"
#include "scripting/scriptmanager.hpp"

using namespace engine;

namespace
{
	struct Rig
	{
		test::MemorySource source;
		core::ScopedAssetSource scoped{source};
		ecs::World world;
		ecs::Scheduler scheduler;

		Rig() { scripting::AddScripting(world, scheduler); }

		ecs::Entity Script(const std::string& asset, const char* name)
		{
			const ecs::Entity entity = world.registry.Create();
			world.registry.Add<ecs::Name>(entity, ecs::Name{name});
			world.registry.Add<graphics::Transform>(entity);
			world.registry.Add<scripting::ScriptComponent>(entity, asset);
			return entity;
		}

		void Update()
		{
			ecs::FrameContext context;
			context.dt = 0.5;
			scheduler.Run(ecs::Phase::Update, world, context);
		}

		[[nodiscard]] scripting::ScriptManager& Manager() { return world.resources.Get<scripting::ScriptManager>(); }
		[[nodiscard]] sol::state& Lua() { return Manager().State().Lua(); }
		bool Run(const char* code) { return Manager().State().ExecuteString(code); }
	};
} // namespace

TEST_CASE("Save reads and writes flags and per-entity values", "[scripting][game]")
{
	Rig rig;
	CHECK(rig.Run("none = Save.SetFlag('door')  noneFlag = Save.Flag('door', 7)"));
	CHECK_FALSE(rig.Lua()["none"].get<bool>()); // no WorldState in the world yet
	CHECK(rig.Lua()["noneFlag"].get<double>() == 7.0);
	CHECK(rig.Run("nanFlag = Save.Flag('x', 0/0)"));
	CHECK(rig.Lua()["nanFlag"].get<double>() == 0.0); // the same with and without a WorldState

	rig.world.resources.Emplace<save::WorldState>();
	CHECK(rig.Run(R"(
		set = Save.SetFlag('door')
		set3 = Save.SetFlag('coins', 3)
		bad = Save.SetFlag('x', 0/0)
		door, coins, absent, has = Save.Flag('door'), Save.Flag('coins'), Save.Flag('nope', 9), Save.HasFlag('coins')
		Save.SetValue('cave', 12, 'open', 1)
		open, missing = Save.Value('cave', 12, 'open'), Save.Value('cave', 12, 'shut')
		Save.MarkRemoved('cave', 5)
		gone, here = Save.IsRemoved('cave', 5), Save.IsRemoved('cave', 6)
	)"));
	CHECK(rig.Lua()["set"].get<bool>());
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
	CHECK(rig.Lua()["door"].get<double>() == 1.0);
	CHECK(rig.Lua()["coins"].get<double>() == 3.0);
	CHECK(rig.Lua()["absent"].get<double>() == 9.0);
	CHECK(rig.Lua()["has"].get<bool>());
	CHECK(rig.Lua()["open"].get<double>() == 1.0);
	CHECK(rig.Lua()["missing"].get_type() == sol::type::none);
	CHECK(rig.Lua()["gone"].get<bool>());
	CHECK_FALSE(rig.Lua()["here"].get<bool>());
	CHECK(rig.world.resources.Get<save::WorldState>().Flag("coins") == 3);
}

TEST_CASE("Loc looks up, formats and switches language", "[scripting][game]")
{
	Rig rig;
	CHECK(rig.Run("plain = Loc.Get('a')  has = Loc.Has('a')  lang = Loc.Language()"));
	CHECK(rig.Lua()["plain"].get<std::string>() == "a"); // no table: the key itself
	CHECK_FALSE(rig.Lua()["has"].get<bool>());

	rig.source.Put("t/en.json", R"({"name":"English","strings":{"a":"Start","b":"Score: {0} of {1}"}})");
	rig.source.Put("t/fr.json", R"({"name":"Francais","strings":{"a":"Commencer","b":"Score : {0} sur {1}"}})");
	auto& text = rig.world.resources.Emplace<data::Localization>();
	ecs::Issues issues;
	REQUIRE(text.Load("t", issues));
	CHECK(rig.Run(R"(
		a = Loc.Get('a')
		b = Loc.Format('b', 3, 'ten')
		okFr = Loc.SetLanguage('fr')
		fr = Loc.Format('b', 4.5, 9)
		badLang = Loc.SetLanguage('zz')
		langs = Loc.Languages()
		current = Loc.Language()
	)"));
	CHECK(rig.Lua()["a"].get<std::string>() == "Start");
	CHECK(rig.Lua()["b"].get<std::string>() == "Score: 3 of ten");
	CHECK(rig.Lua()["okFr"].get<bool>());
	CHECK(rig.Lua()["fr"].get<std::string>() == "Score : 4.5 sur 9");
	CHECK_FALSE(rig.Lua()["badLang"].get<bool>());
	CHECK(rig.Lua()["langs"].get<sol::table>().size() == 2);
	CHECK(rig.Lua()["current"].get<std::string>() == "fr");
	CHECK(rig.Run(R"(
		five = Loc.Format('b', 1, 2, 3, 4, 5)      -- arguments past the fourth are ignored
		holes = Loc.Format('b', nil, 'x')          -- a nil argument is an empty string
		short = Loc.Format('b', 7)                 -- a missing argument leaves {1} as written
	)"));
	CHECK(rig.Lua()["five"].get<std::string>() == "Score : 1 sur 2");
	CHECK(rig.Lua()["holes"].get<std::string>() == "Score :  sur x");
	CHECK(rig.Lua()["short"].get<std::string>() == "Score : 7 sur {1}");
}

TEST_CASE("Tween moves, scales and calls back over fixed updates", "[scripting][game]")
{
	Rig rig;
	rig.source.Put("none.lua", "return {}");
	const ecs::Entity entity = rig.Script("none.lua", "mover");
	CHECK(rig.Run(R"(
		local e = World.Find('mover')
		okPos = Tween.Position(e, 10, 20, 1.0)
		okScale = Tween.Scale(e, 2, 2, 1.0, 'OutQuad')
		badEase = Tween.Position(e, 1, 1, 1.0, 'Wobble')
		badTime = Tween.Position(e, 1, 1, -1)
		last = nil
		okValue = Tween.Value(0, 8, 1.0, 'Linear', function(v) last = v end)
	)"));
	CHECK(rig.Lua()["okPos"].get<bool>());
	CHECK(rig.Lua()["okScale"].get<bool>());
	CHECK_FALSE(rig.Lua()["badEase"].get<bool>());
	CHECK_FALSE(rig.Lua()["badTime"].get<bool>());
	CHECK(rig.Lua()["okValue"].get<bool>());
	rig.Update(); // halfway
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(entity).position.x == 5.0f);
	CHECK(rig.Lua()["last"].get<double>() == 4.0);
	rig.Update();
	const auto& transform = rig.world.registry.GetComponent<graphics::Transform>(entity);
	CHECK(transform.position.x == 10.0f);
	CHECK(transform.position.y == 20.0f);
	CHECK(transform.scale.x == 2.0f);
	CHECK(rig.Lua()["last"].get<double>() == 8.0);
	rig.Update(); // finished: nothing moves any more
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(entity).position.x == 10.0f);
}

TEST_CASE("A tween ends with its entity, and an erroring callback is logged once", "[scripting][game]")
{
	Rig rig;
	rig.source.Put("none.lua", "return {}");
	const ecs::Entity entity = rig.Script("none.lua", "gone");
	CHECK(rig.Run(R"(
		calls = 0
		Tween.Position(World.Find('gone'), 10, 0, 2.0)
		Tween.Value(0, 1, 2.0, 'Linear', function(v) calls = calls + 1 error('boom') end)
		Tween.Value(0, 1, 2.0, 'Linear', function(v) started = started or Tween.Value(0, 1, 1, 'Linear', function() inner = true end) end)
	)"));
	rig.Update();
	rig.world.registry.Destroy(entity);
	rig.Update(); // must not touch the dead entity
	rig.Update();
	CHECK(rig.Lua()["calls"].get<int>() == 1); // stopped after the first error
	CHECK(rig.Lua()["inner"].get<bool>());     // a tween started from a callback ran
	CHECK(rig.Run("Tween.StopAll()"));
}

TEST_CASE("Tween.StopAll is safe from inside a tween callback", "[scripting][game]")
{
	Rig rig;
	CHECK(rig.Run(R"(
		calls = 0
		Tween.Value(0, 1, 2.0, 'Linear', function(v) calls = calls + 1 Tween.StopAll() end)
		Tween.Value(0, 1, 2.0, 'Linear', function(v) other = true end)
	)"));
	rig.Update();
	rig.Update();
	CHECK(rig.Lua()["calls"].get<int>() >= 1);
}

TEST_CASE("Scene.Load asks the game once the pass is over", "[scripting][game]")
{
	Rig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			first = Scene.Load('town')
			second = Scene.Load('cave')
		end
		return S
	)");
	(void)rig.Script("s.lua", "s");
	rig.Update();
	CHECK_FALSE(rig.Lua()["first"].get<bool>()); // no loader set: refused, with an error in the log

	Rig other;
	other.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			first = Scene.Load('town')
			second = Scene.Load('cave')
			empty = Scene.Load('')
		end
		return S
	)");
	std::vector<std::string> loaded;
	other.Manager().SetSceneLoader([&](const std::string& name)
	{
		loaded.push_back(name);
		return true;
	});
	(void)other.Script("s.lua", "s");
	other.Update();
	CHECK(other.Lua()["first"].get<bool>());
	CHECK_FALSE(other.Lua()["empty"].get<bool>());
	CHECK(loaded == std::vector<std::string>{"cave"}); // the last request of the pass
	other.Update();
	CHECK(loaded.size() == 1);
}
