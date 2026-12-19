#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/assetsource.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "memorysource.hpp"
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

		Rig()
		{
			auto& types = world.resources.Emplace<ecs::TypeRegistry>();
			ecs::RegisterEngineComponents(types);
			scripting::RegisterScriptComponents(types);
			scripting::AddScripting(world, scheduler);
		}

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

		[[nodiscard]] sol::state& Lua() { return world.resources.Get<scripting::ScriptManager>().State().Lua(); }
	};
} // namespace

TEST_CASE("Entities can be parented, listed and unparented from a script", "[scripting][hierarchy]")
{
	Rig rig;
	rig.source.Put("p.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if step == nil then
				step = 1
				local a, b = World.Find("a"), World.Find("b")
				beforeNone = b:Parent() == nil
				okSet = b:SetParent(a)
				selfParent = a:SetParent(a)   -- queued; refused when applied
				badArg = b:SetParent(5)
				badStr = b:SetParent("a")
			elseif step == 1 then
				step = 2
				local a, b = World.Find("a"), World.Find("b")
				parentName = b:Parent():Get("Name").value
				kids = #a:Children()
				cycle = a:SetParent(b)      -- queued; refused when applied
			elseif step == 2 then
				step = 3
				local a, b = World.Find("a"), World.Find("b")
				aHasParent = a:Parent() ~= nil
				b:SetParent(nil)
			elseif step == 3 then
				step = 4
				afterNil = World.Find("b"):Parent() == nil
			end
		end
		return S
	)");
	const ecs::Entity a = rig.Script("p.lua", "a");
	const ecs::Entity b = rig.world.registry.Create();
	rig.world.registry.Add<ecs::Name>(b, ecs::Name{"b"});
	for (int i = 0; i < 5; ++i) rig.Update();
	(void)a;
	CHECK(rig.Lua()["beforeNone"].get<bool>());
	CHECK(rig.Lua()["okSet"].get<bool>());
	CHECK_FALSE(rig.Lua()["badArg"].get<bool>());
	CHECK_FALSE(rig.Lua()["badStr"].get<bool>());
	CHECK(rig.Lua()["parentName"].get<std::string>() == "a");
	CHECK(rig.Lua()["kids"].get<int>() == 1);
	CHECK_FALSE(rig.Lua()["aHasParent"].get<bool>()); // the cycle was refused
	CHECK(rig.Lua()["afterNil"].get<bool>());
}

TEST_CASE("Get returns a copy of a component and Set changes only the given fields", "[scripting][hierarchy]")
{
	Rig rig;
	rig.source.Put("g.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			local t = self.entity:Get("Transform")
			startX = t.position.x
			t.position.x = 99                     -- a copy: changes nothing
			okSet = self.entity:Set("Transform", {position = {x = 5, y = 7}})
			missing = self.entity:Get("Collider")
			unknown = self.entity:Get("NoSuchThing")
			badSet = self.entity:Set("Transform", 3)
			self.entity:Set("Transform", {position = {x = 9}})   -- y keeps its value
			addNew = self.entity:Set("Name", {value = "renamed"})
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("g.lua", "orig");
	rig.world.registry.GetComponent<graphics::Transform>(entity).position = {3.0f, 4.0f};
	rig.Update();
	CHECK(rig.Lua()["startX"].get<double>() == 3.0);
	CHECK(rig.Lua()["okSet"].get<bool>());
	CHECK(rig.Lua()["missing"].get_type() != sol::type::table);
	CHECK(rig.Lua()["unknown"].get_type() != sol::type::table);
	CHECK_FALSE(rig.Lua()["badSet"].get<bool>());
	const auto& transform = rig.world.registry.GetComponent<graphics::Transform>(entity);
	CHECK(transform.position.x == 9.0f);
	CHECK(transform.position.y == 7.0f);
	CHECK(rig.world.registry.GetComponent<ecs::Name>(entity).value == "renamed");
}

TEST_CASE("Set cannot write an entity-valued component, and Get on one returns nothing", "[scripting][hierarchy]")
{
	Rig rig;
	rig.source.Put("e.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			queued = self.entity:Set("Parent", {entity = 1})   -- refused: use SetParent
			got = self.entity:Get("Parent")
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("e.lua", "e");
	const ecs::Entity other = rig.world.registry.Create();
	rig.world.registry.Add<ecs::Parent>(entity, ecs::Parent{other});
	rig.Update();
	rig.Update();
	CHECK_FALSE(rig.Lua()["queued"].get<bool>());
	CHECK(rig.Lua()["got"].get_type() != sol::type::table);
	CHECK(rig.world.registry.GetComponent<ecs::Parent>(entity).entity == other); // unchanged
}

TEST_CASE("SetParent to a parent destroyed before the flush leaves the old parent", "[scripting][hierarchy]")
{
	Rig rig;
	rig.source.Put("d.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("d.lua", "d");
	const ecs::Entity oldParent = rig.world.registry.Create();
	const ecs::Entity target = rig.world.registry.Create();
	rig.world.registry.Add<ecs::Name>(target, ecs::Name{"new"});
	rig.world.registry.Add<ecs::Parent>(entity, ecs::Parent{oldParent});
	// Run the callback, then destroy the target before anything applies the queued change.
	scripting::ScriptManager& manager = rig.world.resources.Get<scripting::ScriptManager>();
	CHECK(manager.State().ExecuteString("queued = World.Find(\"d\"):SetParent(World.Find(\"new\"))"));
	CHECK(rig.Lua()["queued"].get<bool>());
	rig.world.registry.Destroy(target);
	rig.Update();
	REQUIRE(rig.world.registry.HasComponent<ecs::Parent>(entity));
	CHECK(rig.world.registry.GetComponent<ecs::Parent>(entity).entity == oldParent);
}

TEST_CASE("Set with a partial table adds a missing component with defaults for the rest", "[scripting][hierarchy]")
{
	Rig rig;
	rig.source.Put("a.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			other = World.Find("other")
			ok = other:Set("Transform", {position = {x = 4}})
		end
		return S
	)");
	(void)rig.Script("a.lua", "a");
	const ecs::Entity other = rig.world.registry.Create();
	rig.world.registry.Add<ecs::Name>(other, ecs::Name{"other"});
	rig.Update();
	CHECK(rig.Lua()["ok"].get<bool>());
	REQUIRE(rig.world.registry.HasComponent<graphics::Transform>(other));
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(other).position.x == 4.0f);
	CHECK(rig.world.registry.GetComponent<graphics::Transform>(other).position.y == 0.0f);
}
