#include <string>

#include <catch2/catch_test_macros.hpp>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "core/assetsource.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "graphics/shape.hpp"
#include "graphics/transform.hpp"
#include "memorysource.hpp"
#include "scripting/scriptmanager.hpp"

using namespace engine;
using scripting::ScriptComponent;
using scripting::ScriptManager;

namespace
{
	// A world with scripting and the engine's component names registered, which spawning needs.
	struct SpawnRig
	{
		test::MemorySource source;
		core::ScopedAssetSource scoped{source};
		ecs::World world;
		ecs::Scheduler scheduler;

		SpawnRig()
		{
			auto& types = world.resources.Emplace<ecs::TypeRegistry>();
			ecs::RegisterEngineComponents(types);
			scripting::RegisterScriptComponents(types);
			scripting::AddScripting(world, scheduler);
		}

		ecs::Entity Script(const std::string& asset)
		{
			const ecs::Entity entity = world.registry.Create();
			world.registry.Add<graphics::Transform>(entity);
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
		[[nodiscard]] sol::state& Lua() { return Manager().State().Lua(); }

		[[nodiscard]] std::size_t Count(const std::string& name)
		{
			std::size_t count = 0;
			world.registry.Each<ecs::Name>([&](ecs::Entity, const ecs::Name& value)
			{
				if (value.value == name) ++count;
			});
			return count;
		}
	};
} // namespace

TEST_CASE("World.Spawn creates an entity with a name, a position and components", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("spawner.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if spawned then return end
			spawned = true
			local e = World.Spawn{ name = "Bullet", x = 12, y = 34,
				components = { Velocity = { x = 5 }, Shape = { kind = "Circle" } } }
			handle = e
			validNow = e:IsValid()
			transformNow = e:HasTransform()
		end
		return S
	)");
	rig.Script("spawner.lua");
	rig.Update();

	CHECK(rig.Lua()["validNow"].get<bool>());          // the handle works at once...
	CHECK_FALSE(rig.Lua()["transformNow"].get<bool>()); // ...but the components arrive when the pass ends
	REQUIRE(rig.Count("Bullet") == 1);
	rig.world.registry.Each<ecs::Name>([&](ecs::Entity entity, const ecs::Name& name)
	{
		if (name.value != "Bullet") return;
		const auto* transform = rig.world.registry.TryGetComponent<graphics::Transform>(entity);
		REQUIRE(transform != nullptr);
		CHECK(transform->position.x == 12.0f);
		CHECK(transform->position.y == 34.0f);
		const auto* velocity = rig.world.registry.TryGetComponent<collision::Velocity>(entity);
		REQUIRE(velocity != nullptr);
		CHECK(velocity->x == 5.0f);
		CHECK(rig.world.registry.HasComponent<graphics::Shape>(entity));
	});
	CHECK(rig.Lua()["handle"].get<sol::object>().is<sol::userdata>()); // still the same entity afterwards
}

TEST_CASE("A transform given with x and y keeps its other fields", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			World.Spawn{ name = "T", x = 3, y = 4, components = { Transform = { rotation = 90 } } }
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update();
	rig.world.registry.Each<ecs::Name, graphics::Transform>([&](ecs::Entity, const ecs::Name& name,
	                                                           const graphics::Transform& transform)
	{
		if (name.value != "T") return;
		CHECK(transform.position.x == 3.0f);
		CHECK(transform.position.y == 4.0f);
		CHECK(transform.rotation == 90.0f);
	});
}

TEST_CASE("A spawned entity can carry a script, which runs from the next update", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("child.lua", R"(
		local C = {}
		function C:OnCreate() created = (created or 0) + 1 end
		function C:OnFixedUpdate() ticks = (ticks or 0) + 1 end
		return C
	)");
	rig.source.Put("parent.lua", R"(
		local P = {}
		function P:OnFixedUpdate()
			if done then return end
			done = true
			World.Spawn{ components = { Script = { asset = "child.lua" } } }
		end
		return P
	)");
	rig.Script("parent.lua");
	rig.Update();
	CHECK(rig.Lua()["created"].get<int>() == 1);
	CHECK(rig.Lua().get<sol::object>("ticks").get_type() == sol::type::lua_nil); // joined too late for this pass
	rig.Update();
	CHECK(rig.Lua()["ticks"].get<int>() == 1);
}

TEST_CASE("Spawning from OnCreate of a spawned entity waits a pass instead of looping", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("breeder.lua", R"(
		local B = {}
		function B:OnCreate()
			generations = (generations or 0) + 1
			World.Spawn{ components = { Script = { asset = "breeder.lua" } } }
		end
		return B
	)");
	rig.Script("breeder.lua"); // created before any pass: runs OnCreate at once
	CHECK(rig.Lua()["generations"].get<int>() == 1);
	rig.Update();
	CHECK(rig.Lua()["generations"].get<int>() == 3); // bounded: one generation per flush, two flushes a pass
	rig.Update();
	CHECK(rig.Lua()["generations"].get<int>() == 5);
}

TEST_CASE("Entity:Add, Remove and Has work with components by name", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if step == nil then
				step = 1
				addedOk = self.entity:Add("Velocity", { x = 7, y = -2 })
				hadBefore = self.entity:Has("Velocity")
				tagOk = self.entity:Add("Interpolation")
			elseif step == 1 then
				step = 2
				hasAfter = self.entity:Has("Velocity")
				removeOk = self.entity:Remove("Velocity")
			elseif step == 2 then
				step = 3
				hasEnd = self.entity:Has("Velocity")
			end
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Lua()["addedOk"].get<bool>());
	CHECK_FALSE(rig.Lua()["hadBefore"].get<bool>());
	const auto* velocity = rig.world.registry.TryGetComponent<collision::Velocity>(entity);
	REQUIRE(velocity != nullptr);
	CHECK(velocity->x == 7.0f);
	CHECK(velocity->y == -2.0f);
	rig.Update();
	CHECK(rig.Lua()["hasAfter"].get<bool>());
	CHECK(rig.Lua()["removeOk"].get<bool>());
	rig.Update();
	CHECK_FALSE(rig.Lua()["hasEnd"].get<bool>());
}

TEST_CASE("Bad component requests are refused and logged without breaking the script", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			unknown = self.entity:Add("NoSuchThing", {})
			notTable = self.entity:Add("Velocity", 5)
			badValue = self.entity:Add("Velocity", { x = print })
			badKey = self.entity:Add("Velocity", { [1] = 1, [3] = 2 })
			wrongField = self.entity:Add("Velocity", { x = "fast" })
			ticks = (ticks or 0) + 1
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("s.lua");
	rig.Update();
	CHECK_FALSE(rig.Lua()["unknown"].get<bool>());
	CHECK_FALSE(rig.Lua()["notTable"].get<bool>());
	CHECK_FALSE(rig.Lua()["badValue"].get<bool>());
	CHECK_FALSE(rig.Lua()["badKey"].get<bool>());
	CHECK(rig.Lua()["wrongField"].get<bool>()); // queued; the field's type is checked when it is applied
	CHECK_FALSE(rig.world.registry.HasComponent<collision::Velocity>(entity));
	rig.Update(); // the instance was not disabled by any of this
	CHECK(rig.Lua()["ticks"].get<int>() == 2);
}

TEST_CASE("A spawned entity destroyed in the same pass is skipped", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			local e = World.Spawn{ name = "Gone", x = 1, y = 1 }
			e:Destroy()
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Count("Gone") == 0);
}

TEST_CASE("Spawning many entities from a script works", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			for i = 1, 500 do World.Spawn{ name = "B", x = i, y = 0, components = { Velocity = { x = 1 } } } end
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Count("B") == 500);
}

TEST_CASE("World.SpawnPrefab loads a scene file, places the root and calls back", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("prefabs/crate.json", R"({
		"format": 1,
		"entities": [
			{ "id": 1, "name": "Crate", "components": { "Transform": { "position": { "x": 0, "y": 0 } } } },
			{ "id": 2, "name": "CrateLid", "parent": 1, "components": { "Transform": { "position": { "x": 0, "y": -8 } } } }
		]
	})");
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			queued = World.SpawnPrefab("prefabs/crate.json", 40, 50, function(root) rootName = root:IsValid() and "ok" or "bad" end)
			missing = World.SpawnPrefab("prefabs/nope.json", 1, 1)
			ticks = (ticks or 0) + 1
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Lua()["queued"].get<bool>());
	CHECK(rig.Lua()["rootName"].get<std::string>() == "ok");
	REQUIRE(rig.Count("Crate") == 1);
	CHECK(rig.Count("CrateLid") == 1);
	rig.world.registry.Each<ecs::Name, graphics::Transform>([&](ecs::Entity, const ecs::Name& name,
	                                                           const graphics::Transform& transform)
	{
		if (name.value != "Crate") return;
		CHECK(transform.position.x == 40.0f);
		CHECK(transform.position.y == 50.0f);
	});
	rig.Update(); // the failed prefab load did not disable the script or retry
	CHECK(rig.Count("Crate") == 1);
}

TEST_CASE("Spawning without a TypeRegistry is refused", "[scripting][spawn]")
{
	test::MemorySource source;
	core::ScopedAssetSource scoped{source};
	ecs::World world;
	ecs::Scheduler scheduler;
	scripting::AddScripting(world, scheduler);
	ScriptManager& manager = world.resources.Get<ScriptManager>();
	CHECK(manager.State().ExecuteString("e = World.Spawn{ name = 'x' } ok = World.SpawnPrefab('p.json')"));
	CHECK(manager.State().Lua().get<sol::object>("e").get_type() == sol::type::lua_nil);
	CHECK_FALSE(manager.State().Lua()["ok"].get<bool>());
}

TEST_CASE("Spawning from OnCollision is applied the same pass", "[scripting][spawn]")
{
	SpawnRig rig;
	rig.source.Put("hit.lua", R"(
		local H = {}
		function H:OnCollision(other)
			if done then return end
			done = true
			World.Spawn{ name = "Spark", x = 1, y = 2 }
		end
		return H
	)");
	const ecs::Entity a = rig.Script("hit.lua");
	rig.world.registry.Add<collision::Collider>(a, collision::Collider{.width = 8, .height = 8});
	const ecs::Entity b = rig.world.registry.Create();
	rig.world.registry.Add<graphics::Transform>(b);
	rig.world.registry.Add<collision::Collider>(b, collision::Collider{.width = 8, .height = 8});
	rig.scheduler.Run(ecs::Phase::Update, rig.world, ecs::FrameContext{.dt = 0.5});
	rig.scheduler.Run(ecs::Phase::Update, rig.world, ecs::FrameContext{.dt = 0.5}); // started on the first
	CHECK(rig.Count("Spark") == 1);
}

TEST_CASE("Entity velocity, body and contact bindings follow physics.hpp", "[scripting][physics]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if step == nil then
				step = 1
				vxBefore = self.entity:VX()
				self.entity:SetBody{ gravityScale = 0.5, bounce = 0.25 }
				self.entity:SetVelocity(10, -4)
			elseif step == 1 then
				step = 2
				vx, vy = self.entity:VX(), self.entity:VY()
				self.entity:AddVelocity(5, 1)
				self.entity:SetBody{ drag = 2 }
				badBody = self.entity:SetBody{ drag = "a lot" }
				c = self.entity:Contacts()
				ground = self.entity:OnGround()
				wet, depth = self.entity:InWater(), self.entity:WaterDepth()
			end
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Lua()["vxBefore"].get<float>() == 0.0f);
	rig.Update();
	CHECK(rig.Lua()["vx"].get<float>() == 10.0f);
	CHECK(rig.Lua()["vy"].get<float>() == -4.0f);
	CHECK_FALSE(rig.Lua()["badBody"].get<bool>());
	const auto* velocity = rig.world.registry.TryGetComponent<collision::Velocity>(entity);
	REQUIRE(velocity != nullptr);
	CHECK(velocity->x == 15.0f);
	CHECK(velocity->y == -3.0f);
	const auto* body = rig.world.registry.TryGetComponent<collision::RigidBody>(entity);
	REQUIRE(body != nullptr);
	CHECK(body->gravityScale == 0.5f); // fields not named by the second SetBody stay
	CHECK(body->bounce == 0.25f);
	CHECK(body->drag == 2.0f);
	CHECK_FALSE(rig.Lua()["c"]["down"].get<bool>());
	CHECK_FALSE(rig.Lua()["ground"].get<bool>());
	CHECK_FALSE(rig.Lua()["wet"].get<bool>());
	CHECK(rig.Lua()["depth"].get<float>() == 0.0f);
}

TEST_CASE("Body contacts and water reach scripts after a physics step", "[scripting][physics]")
{
	SpawnRig rig;
	auto& physics = rig.world.resources.Emplace<collision::PhysicsWorld>();
	physics.gravityY = 100.0f;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			grounded = self.entity:OnGround()
			down = self.entity:Contacts().down
			wet = self.entity:InWater()
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("s.lua");
	// Stand it on a solid floor and read what the step recorded.
	rig.world.registry.Add<collision::Velocity>(entity, collision::Velocity{});
	rig.world.registry.Add<collision::RigidBody>(entity, collision::RigidBody{});
	rig.world.registry.Add<collision::BodyContacts>(entity, collision::BodyContacts{.down = true});
	rig.world.registry.Add<collision::Submerged>(entity, collision::Submerged{.inWater = true, .depth = 0.5f});
	rig.Update();
	CHECK(rig.Lua()["grounded"].get<bool>());
	CHECK(rig.Lua()["down"].get<bool>());
	CHECK(rig.Lua()["wet"].get<bool>());
}

TEST_CASE("Physics.Gravity reads and sets the world's gravity", "[scripting][physics]")
{
	SpawnRig rig;
	ScriptManager& manager = rig.Manager();
	CHECK(manager.State().ExecuteString("ok = Physics.SetGravity(1, 2) gx, gy = Physics.Gravity()"));
	CHECK_FALSE(rig.Lua()["ok"].get<bool>()); // no PhysicsWorld resource yet
	CHECK(rig.Lua()["gy"].get<float>() == 0.0f);
	auto& physics = rig.world.resources.Emplace<collision::PhysicsWorld>();
	CHECK(manager.State().ExecuteString("ok = Physics.SetGravity(3, 900) gx, gy = Physics.Gravity()"));
	CHECK(rig.Lua()["ok"].get<bool>());
	CHECK(physics.gravityX == 3.0f);
	CHECK(physics.gravityY == 900.0f);
	CHECK(rig.Lua()["gy"].get<float>() == 900.0f);
	CHECK(manager.State().ExecuteString("bad = Physics.SetGravity(0, 0/0)"));
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
	CHECK(physics.gravityY == 900.0f);
}

TEST_CASE("A script-spawned body is moved by the physics system", "[scripting][physics]")
{
	SpawnRig rig;
	auto& physics = rig.world.resources.Emplace<collision::PhysicsWorld>();
	physics.gravityY = 100.0f;
	rig.scheduler.Add(ecs::Phase::Update, collision::PhysicsSystem);
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			local e = World.Spawn{ name = "Ball", x = 0, y = 0, components = { Velocity = { x = 10 }, RigidBody = {} } }
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update(); // spawned, and moved by the physics system that runs after the scripts
	rig.Update();
	bool found = false;
	rig.world.registry.Each<ecs::Name, graphics::Transform, collision::Velocity>(
	    [&](ecs::Entity, const ecs::Name& name, const graphics::Transform& transform, const collision::Velocity& v)
	    {
		    if (name.value != "Ball") return;
		    found = true;
		    CHECK(transform.position.x > 0.0f);
		    CHECK(transform.position.y > 0.0f);
		    CHECK(v.y > 0.0f);
	    });
	CHECK(found);
}

TEST_CASE("SetVelocity and AddVelocity compose before the Velocity exists", "[scripting][physics]")
{
	SpawnRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			self.entity:SetVelocity(5, 2)
			self.entity:AddVelocity(1, 3)
			self.entity:AddVelocity(1, 0)
		end
		return S
	)");
	const ecs::Entity entity = rig.Script("s.lua");
	rig.Update();
	const auto* velocity = rig.world.registry.TryGetComponent<collision::Velocity>(entity);
	REQUIRE(velocity != nullptr);
	CHECK(velocity->x == 7.0f);
	CHECK(velocity->y == 5.0f);
}
