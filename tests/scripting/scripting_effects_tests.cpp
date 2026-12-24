#include <limits>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/assetsource.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/name.hpp"
#include "ecs/particles.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "graphics/animator.hpp"
#include "graphics/camera.hpp"
#include "graphics/camerashake.hpp"
#include "graphics/light.hpp"
#include "graphics/screenfade.hpp"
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

		Rig() { scripting::AddScripting(world, scheduler); }

		ecs::Entity Script(const std::string& asset)
		{
			const ecs::Entity entity = world.registry.Create();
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

	std::size_t CountParticles(ecs::Registry& registry)
	{
		std::size_t count = 0;
		registry.Each<ecs::Particle>([&](ecs::Entity, const ecs::Particle&)
		{
			++count;
		});
		return count;
	}
} // namespace

TEST_CASE("Camera reads and moves the camera resource", "[scripting][effects]")
{
	Rig rig;
	CHECK(rig.Run("ok = Camera.SetPosition(1, 2)"));
	CHECK_FALSE(rig.Lua()["ok"].get<bool>()); // no camera in the world yet
	rig.world.resources.Emplace<graphics::Camera>(graphics::Camera{.logicalWidth = 640, .logicalHeight = 360});
	CHECK(rig.Run(R"(
		ok = Camera.SetPosition(10, 20)
		x, y = Camera.Position()
		zoomed = Camera.SetZoom(3.7)
		z = Camera.Zoom()
		low = Camera.SetZoom(-5)
		z2 = Camera.Zoom()
		wx, wy = Camera.ScreenToWorld(30, 60)
		sx, sy = Camera.WorldToScreen(wx, wy)
		bad = Camera.SetPosition(0/0, 1)
	)"));
	CHECK(rig.Lua()["ok"].get<bool>());
	CHECK(rig.Lua()["x"].get<float>() == 10.0f);
	CHECK(rig.Lua()["y"].get<float>() == 20.0f);
	CHECK(rig.Lua()["z"].get<int>() == 3);
	CHECK(rig.Lua()["z2"].get<int>() == 1);
	CHECK(rig.Lua()["wx"].get<float>() == 40.0f); // zoom was clamped to 1: 30 + 10
	CHECK(rig.Lua()["wy"].get<float>() == 80.0f);
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
	CHECK(rig.world.resources.Get<graphics::Camera>().position.x == 10.0f);
}

TEST_CASE("Camera.Shake adds trauma when the game has a shake", "[scripting][effects]")
{
	Rig rig;
	CHECK(rig.Run("a = Camera.Shake(0.5)"));
	CHECK_FALSE(rig.Lua()["a"].get<bool>());
	auto& shake = rig.world.resources.Emplace<graphics::CameraShake>();
	CHECK(rig.Run("b = Camera.Shake(0.5) c = Camera.Shake(0/0)"));
	CHECK(rig.Lua()["b"].get<bool>());
	CHECK_FALSE(rig.Lua()["c"].get<bool>());
	CHECK(shake.Trauma() == 0.5f);
	CHECK(rig.Run("Camera.StopShake()"));
	CHECK_FALSE(shake.IsShaking());
}

TEST_CASE("Screen fades and flashes the fade resource", "[scripting][effects]")
{
	Rig rig;
	CHECK(rig.Run("a = Screen.FadeOut(1) cov = Screen.IsCovered() op = Screen.FadeOpacity()"));
	CHECK_FALSE(rig.Lua()["a"].get<bool>());
	CHECK_FALSE(rig.Lua()["cov"].get<bool>());
	auto& fade = rig.world.resources.Emplace<graphics::ScreenFade>();
	CHECK(rig.Run("Screen.SetFadeColor(10, 20, 300) a = Screen.FadeOut(0) cov = Screen.IsCovered()"));
	CHECK(rig.Lua()["a"].get<bool>());
	CHECK(rig.Lua()["cov"].get<bool>());
	CHECK(fade.color.b == 255); // clamped
	CHECK(rig.Run("Screen.FadeIn(0) cov = Screen.IsCovered() Screen.Flash(255, 0, 0, 1) op = Screen.FadeOpacity()"));
	CHECK_FALSE(rig.Lua()["cov"].get<bool>());
	CHECK(rig.Lua()["op"].get<float>() == 1.0f);
	CHECK(fade.color.r == 255);
	CHECK(fade.color.g == 0);
	CHECK_FALSE(rig.Lua()["Screen"]["FadeOut"].get<sol::function>()(std::numeric_limits<double>::quiet_NaN()).get<bool>());
}

TEST_CASE("Lighting changes the lighting resource", "[scripting][effects]")
{
	Rig rig;
	CHECK(rig.Run("a = Lighting.SetEnabled(true) on = Lighting.IsEnabled()"));
	CHECK_FALSE(rig.Lua()["a"].get<bool>()); // no resource yet
	CHECK_FALSE(rig.Lua()["on"].get<bool>());
	auto& lighting = rig.world.resources.Emplace<graphics::Lighting>();
	CHECK(rig.Run("Lighting.SetEnabled(true) Lighting.SetAmbient(10, 20, 300) Lighting.SetLitBelowLayer(7) "
	              "r, g, b = Lighting.Ambient() on = Lighting.IsEnabled()"));
	CHECK(lighting.enabled);
	CHECK(rig.Lua()["on"].get<bool>());
	CHECK(lighting.ambient.r == 10);
	CHECK(lighting.ambient.b == 255); // clamped
	CHECK(lighting.litBelowLayer == 7);
	CHECK(rig.Lua()["g"].get<int>() == 20);
	CHECK(rig.Run("Lighting.SetLitBelowLayer(-5)"));
	CHECK(lighting.litBelowLayer == 0);
	CHECK(rig.Run("Lighting.SetLitBelowLayer(999)"));
	CHECK(lighting.litBelowLayer == 256);
}

TEST_CASE("Lighting.Ambient is white without a resource", "[scripting][effects]")
{
	Rig rig;
	CHECK(rig.Run("r, g, b = Lighting.Ambient()"));
	CHECK(rig.Lua()["r"].get<int>() == 255);
	CHECK(rig.Lua()["b"].get<int>() == 255);
}

TEST_CASE("Particles.Burst and BurstAt make particles; Clear removes them", "[scripting][effects]")
{
	// BurstAt creates this resource itself when missing, but not inside a locked phase.
	Rig rig;
	rig.world.resources.Emplace<ecs::ParticleSettings>();
	const ecs::Entity look = rig.world.registry.Create();
	rig.world.registry.Add<ecs::ParticleEmitter>(look, ecs::ParticleEmitter{.active = false, .rate = 0.0f});
	rig.world.registry.Add<ecs::Name>(look, ecs::Name{"sparks"});
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			if done then return end
			done = true
			local look = World.Find("sparks")
			burstOk = Particles.Burst(look, 5)
			atOk = Particles.BurstAt(40, 50, 7, look, self.entity)
			noLook = Particles.BurstAt(0, 0, 3, self.entity)   -- no emitter on it
			zero = Particles.BurstAt(0, 0, 0, look)
		end
		return S
	)");
	rig.Script("s.lua");
	rig.Update();
	CHECK(rig.Lua()["burstOk"].get<bool>());
	CHECK(rig.Lua()["atOk"].get<bool>());
	CHECK_FALSE(rig.Lua()["noLook"].get<bool>());
	CHECK_FALSE(rig.Lua()["zero"].get<bool>());
	CHECK(CountParticles(rig.world.registry) == 7); // the BurstAt ones; the emitter's own burst waits for its system
	CHECK(rig.world.registry.GetComponent<ecs::ParticleEmitter>(look).burst == 5);

	CHECK(rig.Run("Particles.Clear()"));
	rig.Update();
	CHECK(CountParticles(rig.world.registry) == 0);
}

TEST_CASE("Animator parameters can be set and read from a script", "[scripting][effects]")
{
	Rig rig;
	rig.source.Put("a.lua", "return {}");
	const ecs::Entity entity = rig.Script("a.lua");
	rig.world.registry.Add<graphics::Animator>(entity);
	const ecs::Entity plain = rig.world.registry.Create();
	rig.world.registry.Add<ecs::Name>(plain, ecs::Name{"plain"});
	CHECK(rig.Run(R"(
		local plain = World.Find("plain")
		noAnim = plain:SetFloat("speed", 1)
		noParam = plain:GetParam("speed")
		noState = plain:AnimState()
	)"));
	CHECK_FALSE(rig.Lua()["noAnim"].get<bool>());
	CHECK(rig.Lua()["noParam"].get<float>() == 0.0f);
	CHECK(rig.Lua()["noState"].get<std::string>().empty());

	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate()
			a = self.entity:SetFloat("speed", 2.5)
			b = self.entity:SetBool("grounded", true)
			c = self.entity:SetTrigger("jump")
			speed, grounded, jump = self.entity:GetParam("speed"), self.entity:GetParam("grounded"), self.entity:GetParam("jump")
			state = self.entity:AnimState()
			bad = self.entity:SetFloat("x", 0/0)
		end
		return S
	)");
	rig.world.registry.Remove<scripting::ScriptComponent>(entity);
	rig.world.registry.Add<scripting::ScriptComponent>(entity, "s.lua");
	rig.Update();
	CHECK(rig.Lua()["a"].get<bool>());
	CHECK(rig.Lua()["speed"].get<float>() == 2.5f);
	CHECK(rig.Lua()["grounded"].get<float>() == 1.0f);
	CHECK(rig.Lua()["jump"].get<float>() == 1.0f);
	CHECK(rig.Lua()["state"].get<std::string>().empty()); // no graph assigned
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
}
