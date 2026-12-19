#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "collision/colliders.hpp"
#include "core/assetsource.hpp"
#include "ecs/name.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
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

		Rig() { scripting::AddScripting(world, scheduler); }

		ecs::Entity Script(const std::string& asset, float x = 0, float y = 0, bool collider = false)
		{
			const ecs::Entity entity = world.registry.Create();
			world.registry.Add<graphics::Transform>(entity).position = {x, y};
			if (collider) world.registry.Add<collision::Collider>(entity, collision::Collider{.width = 10, .height = 10});
			if (!asset.empty()) world.registry.Add<scripting::ScriptComponent>(entity, asset);
			return entity;
		}

		void Update(const input::Input* input = nullptr)
		{
			ecs::FrameContext context;
			context.dt = 0.5;
			context.input = input;
			scheduler.Run(ecs::Phase::Update, world, context);
		}

		[[nodiscard]] scripting::ScriptManager& Manager() { return world.resources.Get<scripting::ScriptManager>(); }
		[[nodiscard]] sol::state& Lua() { return Manager().State().Lua(); }
		bool Run(const char* code) { return Manager().State().ExecuteString(code); }
	};
} // namespace

TEST_CASE("Input reads pads and the mouse", "[scripting][input]")
{
	Rig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			south, east = Input.PadPressed("South"), Input.PadDown("East")
			bogus = Input.PadDown("Nope")
			lx, ly = Input.LeftStick()
			rx, ry = Input.RightStick()
			lt, rt = Input.LeftTrigger(), Input.RightTrigger()
			connected = Input.PadConnected()
			pushed = Input.PadPushed("Right")
			held = Input.PadDirectionHeld("Left")
			mx, my = Input.MousePosition()
			inside = Input.MouseInside()
			click, rclick = Input.MousePressed("Left"), Input.MouseDown("Right")
			wheel = Input.MouseWheel()
			device = Input.LastDevice()
			typed = Input.Typed()
		end
		return S
	)");
	rig.Script("s.lua");
	input::Input in;
	in.pads[0].connected = true;
	in.pads[0].OnButton(input::PadButton::South, true);
	in.pads[0].OnAxis(input::PadAxis::LeftX, 1.0f);
	in.pads[0].OnAxis(input::PadAxis::RightY, -1.0f);
	in.pads[0].OnAxis(input::PadAxis::RightTrigger, 0.75f);
	in.mouse.OnMove({12.0f, 34.0f}, true);
	in.mouse.OnButton(input::MouseButton::Left, true);
	in.mouse.OnWheel(2.0f);
	in.OnText("hi");
	in.lastUsed = input::Device::Pad; // the platform sets this
	rig.Update(&in);

	CHECK(rig.Lua()["south"].get<bool>());
	CHECK_FALSE(rig.Lua()["east"].get<bool>());
	CHECK_FALSE(rig.Lua()["bogus"].get<bool>());
	CHECK(rig.Lua()["lx"].get<float>() == 1.0f);
	CHECK(rig.Lua()["ly"].get<float>() == 0.0f);
	CHECK(rig.Lua()["ry"].get<float>() == -1.0f);
	CHECK(rig.Lua()["rt"].get<float>() > 0.5f); // after the trigger deadzone
	CHECK(rig.Lua()["lt"].get<float>() == 0.0f);
	CHECK(rig.Lua()["connected"].get<bool>());
	CHECK(rig.Lua()["pushed"].get<bool>()); // the left stick is pushed right
	CHECK_FALSE(rig.Lua()["held"].get<bool>());
	CHECK(rig.Lua()["mx"].get<float>() == 12.0f);
	CHECK(rig.Lua()["my"].get<float>() == 34.0f);
	CHECK(rig.Lua()["inside"].get<bool>());
	CHECK(rig.Lua()["click"].get<bool>());
	CHECK_FALSE(rig.Lua()["rclick"].get<bool>());
	CHECK(rig.Lua()["wheel"].get<float>() == 2.0f);
	CHECK(rig.Lua()["typed"].get<std::string>() == "hi");
	CHECK(rig.Lua()["device"].get<std::string>() == "Pad");
}

TEST_CASE("Input calls outside a fixed update are false and zero", "[scripting][input]")
{
	Rig rig;
	CHECK(rig.Run(R"(
		a = Input.PadDown("South") b = Input.MouseDown("Left") x, y = Input.LeftStick() c = Input.PadConnected()
		m = Input.MouseDown("Nope") d = Input.LastDevice() t = Input.Typed() w = Input.WasReleased("Space")
	)"));
	CHECK_FALSE(rig.Lua()["a"].get<bool>());
	CHECK_FALSE(rig.Lua()["b"].get<bool>());
	CHECK(rig.Lua()["x"].get<float>() == 0.0f);
	CHECK_FALSE(rig.Lua()["c"].get<bool>());
	CHECK_FALSE(rig.Lua()["m"].get<bool>());
	CHECK(rig.Lua()["t"].get<std::string>().empty());
	CHECK_FALSE(rig.Lua()["w"].get<bool>());
}

TEST_CASE("Random is seeded and repeatable", "[scripting][random]")
{
	Rig rig;
	CHECK(rig.Run(R"(
		Random.Seed(42)
		a = { Random.Range(1, 1000), Random.Range(1, 1000), Random.Range(1, 1000) }
		u = Random.Unit()
		Random.Seed(42)
		b = { Random.Range(1, 1000), Random.Range(1, 1000), Random.Range(1, 1000) }
		u2 = Random.Unit()
		bad = Random.Seed(-1)
	)"));
	for (int i = 1; i <= 3; ++i)
		CHECK(rig.Lua()["a"][i].get<int>() == rig.Lua()["b"][i].get<int>());
	CHECK(rig.Lua()["u"].get<float>() == rig.Lua()["u2"].get<float>());
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
	// The same seed from C++ gives the same numbers as the Lua call.
	rig.Manager().SeedRandom(42);
	CHECK(rig.Manager().Rng().Range(1, 1000) == rig.Lua()["a"][1].get<int>());
}

TEST_CASE("Random helpers stay in range and keep every element", "[scripting][random]")
{
	Rig rig;
	CHECK(rig.Run(R"(
		Random.Seed(7)
		inRange = true
		for i = 1, 500 do
			local r = Random.Range(5, -3)       -- either order
			if r < -3 or r > 5 then inRange = false end
			local u = Random.Unit()
			if u < 0 or u >= 1 then inRange = false end
		end
		never, always = Random.Chance(0), Random.Chance(1)
		list = { "a", "b", "c", "d", "e" }
		Random.Shuffle(list)
		table.sort(list)
		sorted = table.concat(list)
		pick = Random.Choice({ 10, 20, 30 })
		emptyPick = Random.Choice({})
		onlyThird = true
		for i = 1, 200 do if Random.Weighted({ 0, 0, 5 }) ~= 3 then onlyThird = false end end
		noWeights = Random.Weighted({})
		huge = Random.Weighted({ 1e300, 0, -1e300 })
		hugeRange = Random.Range(0, 1/0)
	)"));
	CHECK(rig.Lua()["inRange"].get<bool>());
	CHECK_FALSE(rig.Lua()["never"].get<bool>());
	CHECK(rig.Lua()["always"].get<bool>());
	CHECK(rig.Lua()["sorted"].get<std::string>() == "abcde");
	const int pick = rig.Lua()["pick"].get<int>();
	CHECK((pick == 10 || pick == 20 || pick == 30));
	CHECK(rig.Lua().get<sol::object>("emptyPick").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua()["onlyThird"].get<bool>());
	CHECK(rig.Lua().get<sol::object>("noWeights").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua()["huge"].get<int>() == 1); // a weight beyond float range is clamped, not undefined
	CHECK(rig.Lua().get<sol::object>("hugeRange").get_type() == sol::type::lua_nil);
}

TEST_CASE("World overlap queries and raycasts find colliders", "[scripting][collision]")
{
	Rig rig;
	const ecs::Entity near = rig.Script("", 0, 0, true);    // box 0..10
	const ecs::Entity far = rig.Script("", 100, 0, true);   // box 100..110
	const ecs::Entity other = rig.Script("", 50, 50, true); // layer 3
	rig.world.registry.GetComponent<collision::Collider>(other).layer = 3;
	rig.world.registry.Add<ecs::Name>(near, ecs::Name{"near"});
	rig.world.registry.Add<ecs::Name>(far, ecs::Name{"far"});
	CHECK(rig.Run(R"(
		box = World.OverlapBox(-5, -5, 20, 20)
		boxCount = #box
		boxFar = World.OverlapBox(95, -5, 20, 20)
		circle = World.OverlapCircle(100, 5, 3)
		point = World.OverlapPoint(5, 5)
		nothing = World.OverlapPoint(300, 300)
		layered = World.OverlapBox(0, 0, 200, 200, World.Layer(3))
		hitEntity, dist, hx, hy = World.Raycast(-20, 5, 1, 0, 500)
		miss = World.Raycast(-20, 5, 0, -1, 500)
		short = World.Raycast(-20, 5, 1, 0, 5)
		badRay = World.Raycast(0, 0, 0, 0, 10)
		bad = World.OverlapBox(0/0, 0, 1, 1)
	)"));
	CHECK(rig.Lua()["boxCount"].get<int>() == 1);
	CHECK(rig.Lua()["box"][1].get<sol::object>().is<sol::userdata>());
	CHECK(rig.Lua()["boxFar"].get<sol::table>().size() == 1);
	CHECK(rig.Lua()["circle"].get<sol::table>().size() == 1);
	CHECK(rig.Lua()["point"].get<sol::table>().size() == 1);
	CHECK(rig.Lua()["nothing"].get<sol::table>().size() == 0);
	CHECK(rig.Lua()["layered"].get<sol::table>().size() == 1); // only the layer 3 collider
	CHECK(rig.Lua()["hitEntity"].get<sol::object>().is<sol::userdata>());
	CHECK(rig.Lua()["dist"].get<float>() > 19.9f);
	CHECK(rig.Lua()["dist"].get<float>() < 20.1f); // the box starts at x = 0, the ray at -20
	CHECK(rig.Lua()["hx"].get<float>() > -0.1f);
	CHECK(rig.Lua()["hx"].get<float>() < 0.1f);
	CHECK(rig.Lua().get<sol::object>("miss").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua().get<sol::object>("short").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua().get<sol::object>("badRay").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua()["bad"].get<sol::table>().size() == 0);
}

TEST_CASE("OnCollisionEnter and OnCollisionExit fire once per contact", "[scripting][collision]")
{
	Rig rig;
	rig.source.Put("watch.lua", R"(
		local W = {}
		function W:OnCollisionEnter(other) enters = (enters or 0) + 1 enteredValid = other:IsValid() end
		function W:OnCollisionExit(other) exits = (exits or 0) + 1 end
		function W:OnCollision(other) stays = (stays or 0) + 1 end
		return W
	)");
	const ecs::Entity watcher = rig.Script("watch.lua", 0, 0, true);
	const ecs::Entity mover = rig.Script("", 100, 0, true);
	rig.Update(); // starts the script; apart
	CHECK(rig.Lua().get<sol::object>("enters").get_type() == sol::type::lua_nil);

	rig.world.registry.GetComponent<graphics::Transform>(mover).position = {5, 0};
	rig.Update();
	rig.Update();
	rig.Update();
	CHECK(rig.Lua()["enters"].get<int>() == 1); // once, though it overlaps for three updates
	CHECK(rig.Lua()["stays"].get<int>() == 3);
	CHECK(rig.Lua()["enteredValid"].get<bool>());
	CHECK(rig.Lua().get<sol::object>("exits").get_type() == sol::type::lua_nil);

	rig.world.registry.GetComponent<graphics::Transform>(mover).position = {100, 0};
	rig.Update();
	CHECK(rig.Lua()["exits"].get<int>() == 1);
	rig.Update();
	CHECK(rig.Lua()["exits"].get<int>() == 1);

	rig.world.registry.GetComponent<graphics::Transform>(mover).position = {5, 0};
	rig.Update();
	CHECK(rig.Lua()["enters"].get<int>() == 2); // a new contact enters again
	rig.world.registry.Destroy(mover);          // an exit when the other thing goes away
	rig.Update();
	CHECK(rig.Lua()["exits"].get<int>() == 2);
	(void)watcher;
}

TEST_CASE("A script with only OnCollisionEnter still gets it", "[scripting][collision]")
{
	Rig rig;
	rig.source.Put("e.lua", "local E = {} function E:OnCollisionEnter(o) hits = (hits or 0) + 1 end return E");
	rig.Script("e.lua", 0, 0, true);
	rig.Script("", 3, 3, true);
	rig.Update();
	rig.Update();
	rig.Update();
	CHECK(rig.Lua()["hits"].get<int>() == 1);
}

TEST_CASE("A raycast that starts inside a collider hits it at distance 0, and the mask filters", "[scripting][collision]")
{
	Rig rig;
	const ecs::Entity first = rig.Script("", 0, 0, true);
	rig.world.registry.Add<ecs::Name>(first, ecs::Name{"first"});
	const ecs::Entity onLayer = rig.Script("", 50, 0, true);
	rig.world.registry.GetComponent<collision::Collider>(onLayer).layer = 2;
	CHECK(rig.Run(R"(
		firstEntity = World.Find("first")
		inside, d = World.Raycast(5, 5, 1, 0, 100)
		masked, md = World.Raycast(-20, 5, 1, 0, 200, World.Layer(2))
		skipSelf, sd = World.Raycast(5, 5, 1, 0, 100, nil, firstEntity)
	)"));
	CHECK(rig.Lua()["inside"].get<sol::object>().is<sol::userdata>());
	CHECK(rig.Lua()["d"].get<float>() < 0.01f);
	CHECK(rig.Lua()["md"].get<float>() > 69.9f); // skips the layer 0 box, hits the one at x = 50
	CHECK(rig.Lua()["md"].get<float>() < 70.1f);
	CHECK(rig.Lua()["sd"].get<float>() > 44.9f); // ignoring the box it starts in, the next one is at x = 50
	CHECK(rig.Lua()["sd"].get<float>() < 45.1f);
}
