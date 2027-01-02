#include <string>

#include <catch2/catch_test_macros.hpp>

#include "collision/colliders.hpp"
#include "core/assetsource.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "memorysource.hpp"
#include "scripting/scriptmanager.hpp"

using namespace engine;
using scripting::ScriptComponent;
using scripting::ScriptManager;
using scripting::ScriptState;

namespace
{
	// A world with scripting added, reading scripts from memory. Update() runs the scheduler's Update phase once.
	struct Rig
	{
		test::MemorySource source;
		core::ScopedAssetSource scoped{source};
		ecs::World world;
		ecs::Scheduler scheduler;

		Rig() { scripting::AddScripting(world, scheduler); }

		ecs::Entity Spawn(const std::string& asset, bool withTransform = true)
		{
			const ecs::Entity entity = world.registry.Create();
			if (withTransform) world.registry.Add<graphics::Transform>(entity);
			world.registry.Add<ScriptComponent>(entity, asset);
			return entity;
		}

		void Update()
		{
			ecs::FrameContext context;
			context.dt = 0.5;
			scheduler.Run(ecs::Phase::Update, world, context);
		}

		[[nodiscard]] ScriptManager& Manager() { return world.resources.Get<ScriptManager>(); }

		[[nodiscard]] double Global(const char* name) { return Manager().State().Lua()[name].get_or(-1.0); }
	};
} // namespace

TEST_CASE("ScriptState runs strings and survives errors", "[scripting]")
{
	ScriptState state;
	CHECK(state.ExecuteString("answer = 6 * 7"));
	CHECK(state.Lua()["answer"].get<int>() == 42);
	CHECK_FALSE(state.ExecuteString("this is not lua"));
	CHECK_FALSE(state.ExecuteString("error('boom')"));
	CHECK_FALSE(state.ExecuteString("local t = nil; return t.x"));
	CHECK(state.ExecuteString("answer = answer + 1")); // the VM is still usable
	CHECK(state.Lua()["answer"].get<int>() == 43);
}

TEST_CASE("ScriptState opens only the safe libraries", "[scripting]")
{
	ScriptState state;
	CHECK(state.ExecuteString("ok = math and string and table and coroutine and true"));
	CHECK(state.Lua()["ok"].get<bool>());
	for (const char* name : {"io", "os", "debug", "package", "require", "dofile", "loadfile"})
	{
		const sol::object value = state.Lua().get<sol::object>(name);
		CHECK(value.get_type() == sol::type::lua_nil);
	}
}

TEST_CASE("ScriptState reads script assets through the AssetSource", "[scripting]")
{
	test::MemorySource source;
	const core::ScopedAssetSource scoped(source);
	source.Put("scripts/a.lua", "return { value = 5 }");
	source.Put("scripts/bad.lua", "return {");
	ScriptState state;
	std::string error;
	const auto result = state.Evaluate("scripts/a.lua", error);
	REQUIRE(result.has_value());
	CHECK(result->as<sol::table>()["value"].get<int>() == 5);
	CHECK_FALSE(state.Evaluate("scripts/bad.lua", error).has_value());
	CHECK_FALSE(error.empty());
	CHECK_FALSE(state.Evaluate("scripts/missing.lua", error).has_value());
	CHECK(state.ExecuteFile("scripts/a.lua"));
}

TEST_CASE("Errors carry a traceback", "[scripting]")
{
	ScriptState state;
	REQUIRE(state.ExecuteString("function fail() error('boom') end"));
	std::string error;
	const sol::object function = state.Lua().get<sol::object>("fail");
	CHECK_FALSE(state.Call(function, error));
	CHECK(error.find("boom") != std::string::npos);
	CHECK(error.find("stack traceback") != std::string::npos);
}

TEST_CASE("A script runs its lifecycle in order", "[scripting]")
{
	Rig rig;
	rig.source.Put("s.lua", R"(
		order = ""
		local S = {}
		function S:OnCreate() order = order .. "C" end
		function S:OnStart() order = order .. "S" end
		function S:OnFixedUpdate(dt) order = order .. "U"; self.entity:SetPosition(self.entity:X() + dt, 3) end
		function S:OnDestroy() order = order .. "D" end
		return S)");
	const ecs::Entity entity = rig.Spawn("s.lua");
	CHECK(rig.Manager().State().Lua()["order"].get_or<std::string>("") ==
	      "C"); // Create runs when the component is added
	rig.Update();
	rig.Update();
	CHECK(rig.Manager().State().Lua()["order"].get<std::string>() == "CSUU");
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(entity).position.x == 1.0f);
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(entity).position.y == 3.0f);
	rig.world.registry.Destroy(entity);
	CHECK(rig.Manager().State().Lua()["order"].get<std::string>() == "CSUUD");
	CHECK(rig.Manager().InstanceCount() == 0);
}

TEST_CASE("Entities sharing a script have independent state", "[scripting]")
{
	Rig rig;
	rig.source.Put("count.lua", R"(
		local C = {}
		function C:OnCreate() self.n = 0 end
		function C:OnFixedUpdate(dt)
			self.n = self.n + 1
			if self.entity:X() > 0 then self.n = self.n + 10; bcount = self.n else acount = self.n end
		end
		return C)");
	const ecs::Entity a = rig.Spawn("count.lua");
	const ecs::Entity b = rig.Spawn("count.lua");
	rig.world.registry.GetComponent<graphics::Transform>(b).position.x = 1;
	rig.Update();
	rig.Update();
	CHECK(rig.Manager().InstanceCount() == 2);
	(void)a;
	CHECK(rig.Global("acount") == 2);
	CHECK(rig.Global("bcount") == 22);
}

TEST_CASE("A failing script is isolated and not retried", "[scripting]")
{
	Rig rig;
	rig.source.Put("bad.lua", R"(
		local B = {}
		function B:OnFixedUpdate(dt) runs = (runs or 0) + 1; error("nope") end
		return B)");
	rig.source.Put("good.lua", R"(
		local G = {}
		function G:OnFixedUpdate(dt) good = (good or 0) + 1 end
		return G)");
	rig.Spawn("bad.lua");
	rig.Spawn("good.lua");
	rig.Update();
	rig.Update();
	rig.Update();
	CHECK(rig.Global("runs") == 1);
	CHECK(rig.Global("good") == 3);
}

TEST_CASE("A script that fails to load is read once", "[scripting]")
{
	Rig rig;
	rig.source.Put("syntax.lua", "return {");
	rig.Spawn("syntax.lua");
	rig.Spawn("syntax.lua");
	rig.Spawn("missing.lua");
	rig.Update();
	rig.Update();
	CHECK(rig.source.Reads("syntax.lua") == 1);
	CHECK(rig.source.Reads("missing.lua") == 1);
}

TEST_CASE("A script must return a table", "[scripting]")
{
	Rig rig;
	rig.source.Put("number.lua", "return 5");
	rig.Spawn("number.lua");
	rig.Update();
	CHECK(rig.source.Reads("number.lua") == 1);
}

TEST_CASE("Entity handles go stale when the entity is destroyed", "[scripting]")
{
	Rig rig;
	rig.source.Put("keeper.lua", R"(
		local K = {}
		function K:OnCreate() kept = self.entity end
		return K)");
	const ecs::Entity entity = rig.Spawn("keeper.lua");
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString("alive_before = kept:IsValid()"));
	CHECK(state.Lua()["alive_before"].get<bool>());
	rig.world.registry.Destroy(entity);
	REQUIRE(state.ExecuteString("alive_after = kept:IsValid(); moved = kept:SetPosition(1, 2); x = kept:X()"));
	CHECK_FALSE(state.Lua()["alive_after"].get<bool>());
	CHECK_FALSE(state.Lua()["moved"].get<bool>());
	CHECK(state.Lua()["x"].get<float>() == 0.0f);
	// A recycled id has a new generation, so the old handle stays invalid.
	const ecs::Entity reused = rig.world.registry.Create();
	REQUIRE(reused.id == entity.id);
	REQUIRE(reused.generation != entity.generation);
	rig.world.registry.Add<graphics::Transform>(reused);
	REQUIRE(state.ExecuteString("still_alive = kept:IsValid()"));
	CHECK_FALSE(state.Lua()["still_alive"].get<bool>());
}

TEST_CASE("Destroy from a script is deferred", "[scripting]")
{
	Rig rig;
	rig.source.Put("suicide.lua", R"(
		local S = {}
		function S:OnFixedUpdate(dt) self.entity:Destroy(); still = self.entity:IsValid() end
		return S)");
	const ecs::Entity entity = rig.Spawn("suicide.lua");
	rig.Update();
	CHECK(rig.Manager().State().Lua()["still"].get<bool>());
	CHECK_FALSE(rig.world.registry.IsAlive(entity)); // the phase's commands were applied when it ended
	CHECK(rig.Manager().InstanceCount() == 0);
}

TEST_CASE("Disabling a script component calls OnDisable and OnEnable", "[scripting]")
{
	Rig rig;
	rig.source.Put("toggle.lua", R"(
		log = ""
		local T = {}
		function T:OnEnable() log = log .. "E" end
		function T:OnDisable() log = log .. "X" end
		function T:OnFixedUpdate(dt) log = log .. "U" end
		return T)");
	const ecs::Entity entity = rig.Spawn("toggle.lua");
	rig.Update();
	rig.world.registry.GetComponent<ScriptComponent>(entity).enabled = false;
	rig.Update();
	rig.Update();
	rig.world.registry.GetComponent<ScriptComponent>(entity).enabled = true;
	rig.Update();
	CHECK(rig.Manager().State().Lua()["log"].get<std::string>() == "UXEU");
}

TEST_CASE("OnCollision reaches both overlapping scripted entities", "[scripting]")
{
	Rig rig;
	rig.source.Put("hit.lua", R"(
		local H = {}
		function H:OnCreate() self.hits = 0 end
		function H:OnCollision(other)
			self.hits = self.hits + 1
			hits_total = (hits_total or 0) + 1
			other_valid = other:IsValid()
		end
		return H)");
	const ecs::Entity a = rig.Spawn("hit.lua");
	const ecs::Entity b = rig.Spawn("hit.lua");
	const ecs::Entity far = rig.Spawn("hit.lua");
	for (const ecs::Entity entity : {a, b, far})
	{
		collision::Collider collider;
		collider.width = 10;
		collider.height = 10;
		rig.world.registry.Add<collision::Collider>(entity, collider);
	}
	rig.world.registry.GetComponent<graphics::Transform>(b).position = {5, 5};
	rig.world.registry.GetComponent<graphics::Transform>(far).position = {100, 100};
	rig.Update();                         // the first update starts the scripts; collisions run after it
	CHECK(rig.Global("hits_total") == 2); // once for a, once for b
	CHECK(rig.Manager().State().Lua()["other_valid"].get<bool>());
}

TEST_CASE("Remaining scripts get OnDestroy when the world goes away", "[scripting]")
{
	test::MemorySource source;
	const core::ScopedAssetSource scoped(source);
	source.Put("bye.lua", R"(
		local B = {}
		function B:OnDestroy() self.entity:Destroy(); Notify() end
		return B)");
	int destroyed = 0;
	{
		ecs::World world;
		ecs::Scheduler scheduler;
		scripting::AddScripting(world, scheduler);
		const ecs::Entity entity = world.registry.Create();
		world.registry.Add<ScriptComponent>(entity, std::string("bye.lua"));
		scripting::ScriptManager& manager = world.resources.Get<ScriptManager>();
		manager.State().Lua().set_function("Notify", [&destroyed]
		{
			++destroyed;
		});
		CHECK(manager.InstanceCount() == 1);
		CHECK(destroyed == 0);
	}
	CHECK(destroyed == 1); // OnDestroy ran at shutdown, and its Destroy() call was ignored without a crash
}

TEST_CASE("Events reach subscribers and are cleaned up with their script", "[scripting]")
{
	Rig rig;
	rig.source.Put("listener.lua", R"(
		local L = {}
		function L:OnCreate()
			self.sub = Events.Subscribe("coin", function(amount, who) total = (total or 0) + amount end)
		end
		return L)");
	const ecs::Entity listener = rig.Spawn("listener.lua");
	ScriptState& state = rig.Manager().State();
	CHECK(rig.Manager().SubscriptionCount() == 1);
	REQUIRE(
	    state.ExecuteString("Events.Publish('coin', 5, 'x'); Events.Publish('coin', 7); Events.Publish('none', 1)"));
	CHECK(rig.Global("total") == 12);
	rig.world.registry.Destroy(listener);
	CHECK(rig.Manager().SubscriptionCount() == 0);
	REQUIRE(state.ExecuteString("Events.Publish('coin', 100)"));
	CHECK(rig.Global("total") == 12);
}

TEST_CASE("C++ can emit events to scripts", "[scripting]")
{
	Rig rig;
	rig.source.Put("listener.lua", R"(
		local L = {}
		function L:OnCreate()
			Events.Subscribe("hit", function(amount, who) hits = (hits or 0) + amount; last = who end)
			Events.Subscribe("hit", function() error("boom") end)
			Events.Subscribe("hit", function(amount) after = (after or 0) + amount end)
		end
		return L)");
	rig.Spawn("listener.lua");
	ScriptManager& manager = rig.Manager();
	manager.Emit("nobody listens"); // no subscribers: nothing happens
	manager.Emit("hit", 3, std::string("ada"));
	manager.Emit("hit", 4, std::string("bob"));
	CHECK(rig.Global("hits") == 7);
	CHECK(manager.State().Lua()["last"].get<std::string>() == "bob");
	CHECK(rig.Global("after") == 7);               // the handler that errors doesn't stop the one after it
	CHECK(manager.State().ExecuteString("x = 1")); // and the state is still usable

	REQUIRE(manager.State().ExecuteString("Events = nil"));
	manager.Emit("hit", 1, std::string("late")); // the script replaced the API: a quiet no-op, not a crash
	CHECK(rig.Global("hits") == 7);
}

TEST_CASE("Events can be unsubscribed, and a failing handler doesn't stop the others", "[scripting]")
{
	ScriptState probe; // only to show the API shape is per-manager: a bare state has no Events table
	CHECK(probe.Lua().get<sol::object>("Events").get_type() == sol::type::lua_nil);

	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString(R"(
		hits = 0
		id = Events.Subscribe("e", function() hits = hits + 1 end)
		Events.Subscribe("e", function() error("bad handler") end)
		Events.Subscribe("e", function() hits = hits + 10 end)
		Events.Publish("e")
		Events.Unsubscribe(id)
		Events.Publish("e"))"));
	CHECK(rig.Global("hits") == 21); // 1+10, then 10 only
}

TEST_CASE("Timers fire on game time, repeat, cancel, and die with their script", "[scripting]")
{
	Rig rig;
	rig.source.Put("timed.lua", R"(
		local T = {}
		function T:OnCreate() Timer.Every(0.5, function() ticks = (ticks or 0) + 1 end) end
		return T)");
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString(R"(
		once = 0
		Timer.After(1.0, function() once = once + 1 end)
		local c = Timer.After(0.5, function() cancelled = true end)
		Timer.Cancel(c))"));
	const ecs::Entity timed = rig.Spawn("timed.lua");
	CHECK(rig.Manager().TimerCount() == 2); // the cancelled one is gone
	rig.Update();                           // dt 0.5: the repeater fires; the 1.0 one has 0.5 left
	CHECK(rig.Global("ticks") == 1);
	CHECK(rig.Global("once") == 0);
	rig.Update(); // 1.0 total: repeater again, one-shot fires
	CHECK(rig.Global("ticks") == 2);
	CHECK(rig.Global("once") == 1);
	CHECK(rig.Manager().TimerCount() == 1);
	rig.world.registry.Destroy(timed);
	CHECK(rig.Manager().TimerCount() == 0);
	rig.Update();
	CHECK(rig.Global("ticks") == 2);
	CHECK(state.Lua().get<sol::object>("cancelled").get_type() == sol::type::lua_nil);
}

TEST_CASE("Invalid timer arguments are refused", "[scripting]")
{
	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString("a = Timer.Every(0, function() end); b = Timer.After(-1, function() end); "
	                            "c = Timer.After(1, 'not a function')"));
	CHECK(rig.Manager().TimerCount() == 0);
	for (const char* name : {"a", "b", "c"})
		CHECK(state.Lua().get<sol::object>(name).get_type() == sol::type::lua_nil);
}

TEST_CASE("World.Find returns a named entity", "[scripting]")
{
	Rig rig;
	const ecs::Entity target = rig.world.registry.Create();
	rig.world.registry.Add<graphics::Transform>(target);
	rig.world.registry.Add<ecs::Name>(target, ecs::Name{"hero"});
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString("h = World.Find('hero'); ok = h:IsValid(); nobody = World.Find('nobody'); "
	                            "h:SetPosition(4, 5)"));
	CHECK(state.Lua()["ok"].get<bool>());
	CHECK(state.Lua().get<sol::object>("nobody").get_type() == sol::type::lua_nil);
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(target).position.x == 4.0f);
}

TEST_CASE("Global scripts run without an entity", "[scripting]")
{
	Rig rig;
	rig.source.Put("rules.lua", R"(
		log = ""
		local R = {}
		function R:OnCreate() log = log .. "C"; Events.Subscribe("won", function() won = true end) end
		function R:OnStart() log = log .. "S" end
		function R:OnFixedUpdate(dt) log = log .. "U"; valid = self.entity:IsValid() end
		return R)");
	CHECK(rig.Manager().AddGlobalScript("rules.lua"));
	CHECK_FALSE(rig.Manager().AddGlobalScript("missing.lua"));
	rig.Update();
	rig.Update();
	ScriptState& state = rig.Manager().State();
	CHECK(state.Lua()["log"].get<std::string>() == "CSUU");
	CHECK_FALSE(state.Lua()["valid"].get<bool>());
	REQUIRE(state.ExecuteString("Events.Publish('won')"));
	CHECK(state.Lua()["won"].get<bool>());
}

TEST_CASE("Removing and re-adding a ScriptComponent swaps the instance", "[scripting]")
{
	Rig rig;
	rig.source.Put("one.lua", "local O = {} function O:OnDestroy() ended = (ended or 0) + 1 end return O");
	rig.source.Put("two.lua", "local T = {} function T:OnCreate() created2 = true end return T");
	const ecs::Entity entity = rig.Spawn("one.lua");
	rig.world.registry.Remove<ScriptComponent>(entity);
	CHECK(rig.Manager().InstanceCount() == 0);
	rig.world.registry.Add<ScriptComponent>(entity, std::string("two.lua"));
	CHECK(rig.Manager().InstanceCount() == 1);
	CHECK(rig.Global("ended") == 1);
	CHECK(rig.Manager().State().Lua()["created2"].get<bool>());
}

TEST_CASE("What a handler schedules belongs to its own script, not the publisher", "[scripting]")
{
	Rig rig;
	rig.source.Put("sub.lua", R"(
		local S = {}
		function S:OnCreate()
			Events.Subscribe("go", function() Timer.Every(1.0, function() fired = (fired or 0) + 1 end) end)
		end
		return S)");
	rig.source.Put("pub.lua", R"(
		local P = {}
		function P:OnFixedUpdate(dt) if not sent then sent = true; Events.Publish("go") end end
		return P)");
	const ecs::Entity subscriber = rig.Spawn("sub.lua");
	const ecs::Entity publisher = rig.Spawn("pub.lua");
	rig.Update();
	CHECK(rig.Manager().TimerCount() == 1);
	rig.world.registry.Destroy(publisher); // the timer is the subscriber's, so it stays
	CHECK(rig.Manager().TimerCount() == 1);
	rig.world.registry.Destroy(subscriber);
	CHECK(rig.Manager().TimerCount() == 0);
	CHECK(rig.Manager().SubscriptionCount() == 0);
}

TEST_CASE("Bad ids passed to Unsubscribe and Cancel are ignored", "[scripting]")
{
	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(
	    state.ExecuteString("Events.Unsubscribe(-5); Events.Unsubscribe(0/0); Timer.Cancel(1e300); Timer.Cancel(0)"));
}

TEST_CASE("Reload swaps the script, keeping saved state", "[scripting]")
{
	Rig rig;
	rig.source.Put("counter.lua", R"(
		local C = {}
		function C:OnCreate() self.n = 0; created = (created or 0) + 1 end
		function C:OnStart() started = (started or 0) + 1 end
		function C:OnFixedUpdate(dt) self.n = self.n + 1; n = self.n end
		function C:SaveState() return { n = self.n } end
		function C:LoadState(data) self.n = data.n end
		return C)");
	rig.Spawn("counter.lua");
	rig.Update();
	rig.Update();
	REQUIRE(rig.Global("n") == 2);
	rig.source.Put("counter.lua", R"(
		local C = {}
		function C:OnCreate() self.n = 0; created = (created or 0) + 1 end
		function C:OnStart() started = (started or 0) + 1 end
		function C:OnFixedUpdate(dt) self.n = self.n + 100; n = self.n end
		function C:SaveState() return { n = self.n } end
		function C:LoadState(data) self.n = data.n end
		return C)");
	REQUIRE(rig.Manager().Reload("counter.lua"));
	rig.Update();
	CHECK(rig.Global("n") == 102); // state carried over (2), then the new behaviour
	CHECK(rig.Global("created") == 2);
	CHECK(rig.Global("started") == 1); // a started instance isn't started again
}

TEST_CASE("Reload restarts the scripts of an asset in entity order", "[scripting]")
{
	Rig rig;
	const char* source = R"(
		local C = {}
		function C:OnCreate() made = (made or 0) + 1; self.tag = made end
		function C:SaveState() return { tag = self.tag } end
		function C:LoadState(data) self.tag = data.tag; order = (order or "") .. data.tag end
		return C)";
	rig.source.Put("tagged.lua", source);
	for (int i = 0; i < 8; ++i)
		rig.Spawn("tagged.lua");
	rig.Update();
	rig.source.Put("tagged.lua", std::string(source) + " "); // a changed file
	REQUIRE(rig.Manager().Reload("tagged.lua"));
	// The scripts were made in entity order, so they restart in that order whatever the map's hash order is.
	CHECK(rig.Manager().State().Lua()["order"].get<std::string>() == "12345678");
}

TEST_CASE("A failed reload keeps the old script running", "[scripting]")
{
	Rig rig;
	rig.source.Put("a.lua", "local A = {} function A:OnFixedUpdate(dt) ticks = (ticks or 0) + 1 end return A");
	rig.Spawn("a.lua");
	rig.Update();
	rig.source.Put("a.lua", "return {");
	CHECK_FALSE(rig.Manager().Reload("a.lua"));
	rig.Update();
	CHECK(rig.Global("ticks") == 2);
	CHECK(rig.Manager().InstanceCount() == 1);
}

TEST_CASE("Reload fixes a script that failed at runtime", "[scripting]")
{
	Rig rig;
	rig.source.Put("flaky.lua",
	               "local F = {} function F:OnStart() error('bad') end function F:OnFixedUpdate() x = 1 end return F");
	rig.Spawn("flaky.lua");
	rig.Update();
	CHECK(rig.Manager().State().Lua().get<sol::object>("x").get_type() == sol::type::lua_nil);
	rig.source.Put(
	    "flaky.lua",
	    "local F = {} function F:OnStart() started = true end function F:OnFixedUpdate() x = 1 end return F");
	REQUIRE(rig.Manager().Reload("flaky.lua"));
	rig.Update();
	CHECK(rig.Global("x") == 1);
	CHECK(rig.Manager().State().Lua()["started"].get<bool>());
}

TEST_CASE("Reload drops the old subscriptions and timers", "[scripting]")
{
	Rig rig;
	const std::string body = R"(
		local S = {}
		function S:OnCreate()
			Events.Subscribe("e", function() calls = (calls or 0) + 1 end)
			Timer.Every(1, function() end)
		end
		return S)";
	rig.source.Put("s.lua", body);
	rig.Spawn("s.lua");
	REQUIRE(rig.Manager().SubscriptionCount() == 1);
	rig.source.Put("s.lua", body);
	REQUIRE(rig.Manager().Reload("s.lua"));
	CHECK(rig.Manager().SubscriptionCount() == 1);
	CHECK(rig.Manager().TimerCount() == 1);
}

TEST_CASE("Hot reload waits for a changed file to settle", "[scripting]")
{
	Rig rig;
	rig.source.Put("h.lua", "local H = {} function H:OnFixedUpdate() v = 1 end return H");
	rig.Spawn("h.lua");
	rig.Update();
	CHECK(rig.Manager().ReloadChanged() == 0); // nothing changed
	rig.source.Put("h.lua", "local H = {} function H:OnFixedUpdate() v = 2 end return H");
	CHECK(rig.Manager().ReloadChanged() == 0); // seen once
	rig.source.Put("h.lua", "local H = {} function H:OnFixedUpdate() v = 3 end return H");
	CHECK(rig.Manager().ReloadChanged() == 0); // changed again while we looked: still settling
	CHECK(rig.Manager().ReloadChanged() == 1); // stable on the second look
	rig.Update();
	CHECK(rig.Global("v") == 3);
	CHECK(rig.Manager().ReloadChanged() == 0);
}

TEST_CASE("Hot reload runs on its own while enabled", "[scripting]")
{
	Rig rig;
	rig.source.Put("auto.lua", "local A = {} function A:OnFixedUpdate() v = 1 end return A");
	rig.Spawn("auto.lua");
	rig.Manager().EnableHotReload(0.5); // each Update in this rig is 0.5 s
	rig.Update();
	rig.source.Put("auto.lua", "local A = {} function A:OnFixedUpdate() v = 2 end return A");
	rig.Update(); // sees the change
	rig.Update(); // sees it unchanged: reloads, and this update runs the new script
	rig.Update();
	CHECK(rig.Global("v") == 2);
}

TEST_CASE("SaveState must return plain data", "[scripting]")
{
	Rig rig;
	rig.source.Put("bad.lua", R"(
		local B = {}
		function B:SaveState() return { fn = function() end } end
		return B)");
	rig.source.Put("good.lua", R"(
		local G = {}
		function G:SaveState() return { hp = 5, name = "x", nested = { 1, 2, true } } end
		return G)");
	rig.source.Put("self.lua", R"(
		local S = {}
		function S:SaveState() local t = {}; t.me = t; return t end
		return S)");
	const ecs::Entity bad = rig.Spawn("bad.lua");
	const ecs::Entity good = rig.Spawn("good.lua");
	const ecs::Entity cyclic = rig.Spawn("self.lua");
	CHECK_FALSE(rig.Manager().CaptureState(bad).has_value());
	CHECK_FALSE(rig.Manager().CaptureState(cyclic).has_value());
	const auto saved = rig.Manager().CaptureState(good);
	REQUIRE(saved.has_value());
	CHECK((*saved)["hp"].get<int>() == 5);
}

TEST_CASE("Profiling counts callbacks and warns once on slow ones", "[scripting]")
{
	Rig rig;
	rig.source.Put("slow.lua", R"(
		local S = {}
		function S:OnFixedUpdate() local x = 0; for i = 1, 200000 do x = x + i end end
		return S)");
	rig.Spawn("slow.lua");
	rig.Update();
	CHECK(rig.Manager().Profile().empty()); // off by default
	rig.Manager().EnableProfiling(0.0000001);
	rig.Update();
	rig.Update();
	const auto profile = rig.Manager().Profile();
	REQUIRE_FALSE(profile.empty());
	CHECK(profile.front().callback == "OnFixedUpdate");
	CHECK(profile.front().calls == 2);
	CHECK(profile.front().totalSeconds > 0);
	rig.Manager().ResetProfile();
	CHECK(rig.Manager().Profile().empty());
}

TEST_CASE("A timer whose callback errors is cancelled", "[scripting]")
{
	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString("n = 0; Timer.Every(0.5, function() n = n + 1; error('x') end)"));
	rig.Update();
	rig.Update();
	CHECK(rig.Global("n") == 1);
	CHECK(rig.Manager().TimerCount() == 0);
}

TEST_CASE("A handler can unsubscribe a later one during Publish", "[scripting]")
{
	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString(R"(
		calls = ""
		Events.Subscribe("e", function() calls = calls .. "a"; Events.Unsubscribe(second) end)
		second = Events.Subscribe("e", function() calls = calls .. "b" end)
		Events.Publish("e"))"));
	CHECK(state.Lua()["calls"].get<std::string>() == "a");
}

TEST_CASE("A repeating timer fires once after a long stall", "[scripting]")
{
	Rig rig;
	ScriptState& state = rig.Manager().State();
	REQUIRE(state.ExecuteString("n = 0; Timer.Every(0.1, function() n = n + 1 end)"));
	rig.Update(); // 0.5 s passes in one step
	CHECK(rig.Global("n") == 1);
}

TEST_CASE("A global script that errors stops running", "[scripting]")
{
	Rig rig;
	rig.source.Put("g.lua", "local G = {} function G:OnFixedUpdate() runs = (runs or 0) + 1; error('x') end return G");
	REQUIRE(rig.Manager().AddGlobalScript("g.lua"));
	rig.Update();
	rig.Update();
	CHECK(rig.Global("runs") == 1);
}

TEST_CASE("Reloading one global script leaves another's subscriptions and timers alone", "[scripting]")
{
	Rig rig;
	const std::string body = R"(
		local G = {}
		function G:OnCreate() Events.Subscribe("e", function() hits = (hits or 0) + 1 end); Timer.Every(1, function() end) end
		return G)";
	rig.source.Put("g1.lua", body);
	rig.source.Put("g2.lua", body);
	REQUIRE(rig.Manager().AddGlobalScript("g1.lua"));
	REQUIRE(rig.Manager().AddGlobalScript("g2.lua"));
	REQUIRE(rig.Manager().State().ExecuteString("Events.Subscribe('e', function() hits = (hits or 0) + 100 end)"));
	CHECK(rig.Manager().SubscriptionCount() == 3);
	rig.source.Put("g1.lua", body);
	REQUIRE(rig.Manager().Reload("g1.lua"));
	CHECK(rig.Manager().SubscriptionCount() == 3); // g1 resubscribed; g2 and the string's are untouched
	CHECK(rig.Manager().TimerCount() == 2);
	REQUIRE(rig.Manager().State().ExecuteString("Events.Publish('e')"));
	CHECK(rig.Global("hits") == 102);
}

TEST_CASE("Hot reload picks up a script that failed to load once the file is fixed", "[scripting]")
{
	Rig rig;
	rig.source.Put("typo.lua", "local T = {} function T:OnFixedUpdate() ran = (ran or 0) + 1 end return T end");
	rig.Spawn("typo.lua");
	rig.Update();
	CHECK(rig.Manager().State().Lua().get<sol::object>("ran").get_type() == sol::type::lua_nil);
	rig.source.Put("typo.lua", "local T = {} function T:OnFixedUpdate() ran = (ran or 0) + 1 end return T");
	CHECK(rig.Manager().ReloadChanged() == 0); // seen once
	CHECK(rig.Manager().ReloadChanged() == 1); // stable: reloaded
	rig.Update();
	CHECK(rig.Global("ran") == 1);
}

TEST_CASE("A script file that appears later is picked up", "[scripting]")
{
	Rig rig;
	rig.Spawn("late.lua"); // not there yet
	rig.Update();
	rig.source.Put("late.lua", "local L = {} function L:OnFixedUpdate() ran = true end return L");
	CHECK(rig.Manager().ReloadChanged() == 0);
	CHECK(rig.Manager().ReloadChanged() == 1);
	rig.Update();
	CHECK(rig.Manager().State().Lua()["ran"].get<bool>());
}

TEST_CASE("A deleted script file is not reloaded on first sight", "[scripting]")
{
	Rig rig;
	rig.source.Put("d.lua", "local D = {} function D:OnFixedUpdate() ticks = (ticks or 0) + 1 end return D");
	rig.Spawn("d.lua");
	rig.Update();
	rig.source.Remove("d.lua");
	CHECK(rig.Manager().ReloadChanged() == 0);
	rig.Update();
	CHECK(rig.Global("ticks") == 2); // the old version keeps running
}

TEST_CASE("A deleted script file waits one more check before the reload is tried", "[scripting]")
{
	Rig rig;
	rig.source.Put("gone.lua", "local G = {} return G");
	rig.Spawn("gone.lua");
	rig.Update();
	rig.source.Remove("gone.lua");
	CHECK(rig.Manager().ReloadChanged() == 0); // seen once
	CHECK(rig.Manager().ReloadChanged() == 0); // settled, but a missing file can't be reloaded
	CHECK(rig.Manager().InstanceCount() == 1);
}

TEST_CASE("CaptureState and RestoreState round-trip an entity script's state", "[scripting]")
{
	Rig rig;
	rig.source.Put("hp.lua", R"(
		local H = {}
		function H:OnCreate() self.hp = 10 end
		function H:SaveState() return { hp = self.hp } end
		function H:LoadState(d) self.hp = d.hp; loaded = d.hp end
		return H)");
	const ecs::Entity entity = rig.Spawn("hp.lua");
	const auto saved = rig.Manager().CaptureState(entity);
	REQUIRE(saved.has_value());
	sol::table edited = rig.Manager().State().Lua().create_table();
	edited["hp"] = 3;
	CHECK(rig.Manager().RestoreState(entity, edited));
	CHECK(rig.Global("loaded") == 3);
	CHECK_FALSE(rig.Manager().RestoreState(rig.world.registry.Create(), edited)); // no script on that entity
}

TEST_CASE("SaveState limits: deep nesting, shared sub-tables and many tables are rejected", "[scripting]")
{
	Rig rig;
	rig.source.Put("deep.lua", R"(
		local D = {}
		function D:SaveState() local t = {}; local c = t; for i = 1, 40 do c.n = {}; c = c.n end; return t end
		return D)");
	rig.source.Put("ok.lua", R"(
		local O = {}
		function O:SaveState() local t = {}; local c = t; for i = 1, 10 do c.n = {}; c = c.n end; return t end
		return O)");
	rig.source.Put("dag.lua", R"(
		local G = {}
		function G:SaveState()
			local t = {}
			for i = 1, 16 do t = { a = t, b = t } end -- 2^16 paths to the same two tables
			return t
		end
		return G)");
	const ecs::Entity deep = rig.Spawn("deep.lua");
	const ecs::Entity fine = rig.Spawn("ok.lua");
	const ecs::Entity dag = rig.Spawn("dag.lua");
	CHECK_FALSE(rig.Manager().CaptureState(deep).has_value());
	CHECK(rig.Manager().CaptureState(fine).has_value());
	CHECK_FALSE(rig.Manager().CaptureState(dag).has_value());
}

TEST_CASE("An instruction budget stops a runaway script and the engine goes on", "[scripting]")
{
	Rig rig;
	rig.Manager().State().SetInstructionBudget(10000);
	rig.source.Put("loop.lua", "local L = {} function L:OnFixedUpdate() while true do end end return L");
	rig.source.Put("fine.lua", "local F = {} function F:OnFixedUpdate() ticks = (ticks or 0) + 1 end return F");
	rig.Spawn("loop.lua");
	rig.Spawn("fine.lua");
	rig.Update();
	rig.Update();
	CHECK(rig.Global("ticks") == 2); // the other script kept running; the loop's instance was disabled
}

TEST_CASE("The instruction budget applies to ExecuteString and Call", "[scripting]")
{
	ScriptState state;
	state.SetInstructionBudget(10000);
	CHECK_FALSE(state.ExecuteString("while true do end"));
	CHECK(state.ExecuteString("x = 1")); // the budget is disarmed after the failed call
	std::string error;
	REQUIRE(state.ExecuteString("function spin() while true do end end"));
	CHECK_FALSE(state.Call(state.Lua().get<sol::object>("spin"), error));
	CHECK(error.find("instruction budget exceeded") != std::string::npos);
	state.SetInstructionBudget(0); // off: a finite loop of any length is fine
	CHECK(state.ExecuteString("local n = 0; for i = 1, 100000 do n = n + 1 end"));
}

TEST_CASE("The instruction budget covers script loading and nested calls", "[scripting]")
{
	test::MemorySource source;
	const core::ScopedAssetSource scoped(source);
	source.Put("scripts/loop.lua", "while true do end");
	ScriptState state;
	state.SetInstructionBudget(10000);
	std::string error;
	CHECK_FALSE(state.Evaluate("scripts/loop.lua", error).has_value());
	CHECK(error.find("instruction budget exceeded") != std::string::npos);
	// A call made from inside a call shares the outer budget instead of getting a fresh one.
	REQUIRE(state.ExecuteString("function inner() local n = 0 for i = 1, 2000 do n = n + 1 end end"));
	REQUIRE(state.ExecuteString("function outer() inner() inner() inner() end"));
	CHECK(state.Call(state.Lua().get<sol::object>("inner"), error));       // one call fits the budget alone
	CHECK_FALSE(state.Call(state.Lua().get<sol::object>("outer"), error)); // three together do not
}

TEST_CASE("The instruction budget covers coroutines", "[scripting]")
{
	ScriptState state;
	state.SetInstructionBudget(10000); // before the coroutines exist, so they copy the hook
	REQUIRE(state.ExecuteString("co = coroutine.create(function() while true do end end)"));
	REQUIRE(state.ExecuteString("co2 = coroutine.wrap(function() for i = 1, 5000 do end return 1 end)"));
	CHECK_FALSE(state.ExecuteString("assert(coroutine.resume(co))"));
	// With the budget off, a coroutine that still carries the hook runs normally.
	state.SetInstructionBudget(0);
	CHECK(state.ExecuteString("assert(co2() == 1)"));
	// A script cannot swallow the error with resume and carry on.
	state.SetInstructionBudget(10000);
	CHECK_FALSE(state.ExecuteString(
	    "local c = coroutine.create(function() while true do end end) coroutine.resume(c) while true do end"));
	CHECK(state.ExecuteString("y = 2"));
}

TEST_CASE("A memory limit turns a runaway allocation into a script error", "[scripting]")
{
	ScriptState state;
	const std::size_t baseline = state.MemoryUsed();
	CHECK(baseline > 0);
	state.SetMemoryLimit(baseline + 256 * 1024);
	CHECK_FALSE(state.ExecuteString("local t = {}; for i = 1, 10000000 do t[i] = {i} end"));
	CHECK(state.MemoryUsed() < baseline + 256 * 1024 + 64 * 1024);
	CHECK(state.ExecuteString("small = 1")); // still usable
	state.SetMemoryLimit(0);
	CHECK(state.ExecuteString("local t = {}; for i = 1, 20000 do t[i] = {i} end"));
}

TEST_CASE("Scripts declaring a newer API version are refused", "[scripting]")
{
	Rig rig;
	rig.source.Put("new.lua", "local N = { ApiVersion = 99 } function N:OnFixedUpdate() ran = true end return N");
	rig.source.Put("text.lua", "local T = { ApiVersion = \"2\" } function T:OnFixedUpdate() text = true end return T");
	rig.source.Put("nan.lua", "local T = { ApiVersion = 0/0 } function T:OnFixedUpdate() nan = true end return T");
	rig.Spawn("text.lua");
	rig.Spawn("nan.lua");
	rig.source.Put("current.lua",
	               "local C = { ApiVersion = Script.ApiVersion } function C:OnFixedUpdate() ok = true end return C");
	rig.Spawn("new.lua");
	rig.Spawn("current.lua");
	rig.Update();
	CHECK(rig.Manager().State().Lua().get<sol::object>("ran").get_type() == sol::type::lua_nil);
	CHECK(rig.Manager().State().Lua()["ok"].get<bool>());
	CHECK(rig.Manager().State().Lua().get<sol::object>("text").get_type() == sol::type::lua_nil);
	CHECK(rig.Manager().State().Lua().get<sol::object>("nan").get_type() == sol::type::lua_nil);
	CHECK(rig.Manager().State().Lua()["Script"]["ApiVersion"].get<int>() == scripting::kScriptApiVersion);
}
