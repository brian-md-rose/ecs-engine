// Lua's Camera, Screen (fade and flash), Particles, and the animator methods on an entity. These work on resources and
// components a game may or may not have: a call with the thing missing does nothing and says so by returning false.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <tuple>

#include "core/log.hpp"
#include "ecs/particles.hpp"
#include "entityref.hpp"
#include "graphics/animator.hpp"
#include "graphics/camera.hpp"
#include "graphics/camerashake.hpp"
#include "graphics/color.hpp"
#include "graphics/light.hpp"
#include "graphics/screenfade.hpp"
#include "scripting/scriptmanager.hpp"

namespace engine::scripting
{
	namespace
	{
		using detail::EntityRef;

		std::uint8_t Channel(double value)
		{
			if (!std::isfinite(value)) return 0;
			return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
		}
	} // namespace

	void ScriptManager::BindEffectsApi()
	{
		sol::state& lua = state.Lua();

		// Camera: the world's graphics::Camera resource. Shake needs a graphics::CameraShake resource, which the game
		// updates and applies (it owns when the camera is positioned).
		sol::table camera = lua.create_table();
		camera.set_function("Position", [this]() -> std::tuple<float, float>
		{
			const auto* cam = world->resources.TryGet<graphics::Camera>();
			if (cam == nullptr) return {0.0f, 0.0f};
			return {cam->position.x, cam->position.y};
		});
		camera.set_function("SetPosition", [this](float x, float y)
		{
			auto* cam = world->resources.TryGet<graphics::Camera>();
			if (cam == nullptr || !std::isfinite(x) || !std::isfinite(y)) return false;
			cam->position = {x, y};
			return true;
		});
		camera.set_function("Zoom", [this]
		{
			const auto* cam = world->resources.TryGet<graphics::Camera>();
			return cam != nullptr ? cam->EffectiveZoom() : 1;
		});
		camera.set_function("SetZoom", [this](double zoom)
		{
			auto* cam = world->resources.TryGet<graphics::Camera>();
			if (cam == nullptr || !std::isfinite(zoom)) return false;
			cam->zoom = static_cast<int>(std::clamp(std::floor(zoom), 1.0, 64.0));
			return true;
		});
		// The world point under a screen position, and the other way round.
		camera.set_function("ScreenToWorld", [this](float x, float y) -> std::tuple<float, float>
		{
			const auto* cam = world->resources.TryGet<graphics::Camera>();
			if (cam == nullptr) return {x, y};
			const graphics::Position at = cam->ScreenToWorld({x, y});
			return {at.x, at.y};
		});
		camera.set_function("WorldToScreen", [this](float x, float y) -> std::tuple<float, float>
		{
			const auto* cam = world->resources.TryGet<graphics::Camera>();
			if (cam == nullptr) return {x, y};
			const graphics::Position at = cam->WorldToScreen({x, y});
			return {at.x, at.y};
		});
		camera.set_function("Shake", [this](float amount)
		{
			auto* shake = world->resources.TryGet<graphics::CameraShake>();
			if (shake == nullptr || !std::isfinite(amount)) return false;
			shake->Add(amount);
			return true;
		});
		camera.set_function("StopShake", [this]
		{
			if (auto* shake = world->resources.TryGet<graphics::CameraShake>()) shake->Stop();
		});
		lua["Camera"] = std::move(camera);

		// Screen: the graphics::ScreenFade resource (fade out and in, flash). Colours are 0 to 255.
		sol::table screen = lua.create_table();
		auto fade = [this]() { return world->resources.TryGet<graphics::ScreenFade>(); };
		screen.set_function("FadeOut", [fade](float seconds)
		{
			auto* f = fade();
			if (f == nullptr || !std::isfinite(seconds)) return false;
			f->FadeOut(std::max(0.0f, seconds));
			return true;
		});
		screen.set_function("FadeIn", [fade](float seconds)
		{
			auto* f = fade();
			if (f == nullptr || !std::isfinite(seconds)) return false;
			f->FadeIn(std::max(0.0f, seconds));
			return true;
		});
		screen.set_function("Cover", [fade]
		{
			auto* f = fade();
			if (f == nullptr) return false;
			f->Cover();
			return true;
		});
		screen.set_function("Flash", [fade](double r, double g, double b, sol::optional<float> seconds)
		{
			auto* f = fade();
			const float length = seconds.value_or(0.2f);
			if (f == nullptr || !std::isfinite(length)) return false;
			f->Flash(graphics::Color{Channel(r), Channel(g), Channel(b), 255}, std::max(0.0f, length));
			return true;
		});
		screen.set_function("SetFadeColor", [fade](double r, double g, double b)
		{
			auto* f = fade();
			if (f == nullptr) return false;
			f->color = graphics::Color{Channel(r), Channel(g), Channel(b), 255};
			return true;
		});
		screen.set_function("IsCovered", [fade]
		{
			const auto* f = fade();
			return f != nullptr && f->IsCovered();
		});
		screen.set_function("FadeOpacity", [fade]
		{
			const auto* f = fade();
			return f != nullptr ? f->Opacity() : 0.0f;
		});
		lua["Screen"] = std::move(screen);

		// Lighting: the graphics::Lighting resource, which the game also hands to its Renderer2D with UseLighting. Lights
		// themselves are the "Light" component (entity:Add("Light"), entity:Set("Light", {radius = 64})).
		sol::table lighting = lua.create_table();
		const auto settings = [this]() { return world->resources.TryGet<graphics::Lighting>(); };
		lighting.set_function("SetEnabled", [settings](bool on)
		{
			auto* l = settings();
			if (l == nullptr) return false;
			l->enabled = on;
			return true;
		});
		lighting.set_function("IsEnabled", [settings]
		{
			const auto* l = settings();
			return l != nullptr && l->enabled;
		});
		lighting.set_function("SetAmbient", [settings](double r, double g, double b)
		{
			auto* l = settings();
			if (l == nullptr) return false;
			l->ambient = graphics::Color{Channel(r), Channel(g), Channel(b), 255};
			return true;
		});
		lighting.set_function("Ambient", [settings]() -> std::tuple<int, int, int>
		{
			const auto* l = settings();
			if (l == nullptr) return {255, 255, 255};
			return {l->ambient.r, l->ambient.g, l->ambient.b};
		});
		lighting.set_function("SetLitBelowLayer", [settings](int layer)
		{
			auto* l = settings();
			if (l == nullptr) return false;
			l->litBelowLayer = std::clamp(layer, 0, 256);
			return true;
		});
		lua["Lighting"] = std::move(lighting);

		// Particles. BurstAt and Clear are queued, because they create or destroy entities (see PendingOp); Burst only
		// writes a value on an existing emitter, so it applies at once.
		sol::table particles = lua.create_table();
		// Adds `count` to the entity's emitter, which spawns them on its next update.
		particles.set_function("Burst", [this](const EntityRef& emitter, int count)
		{
			if (!emitter.IsValid() || count <= 0) return false;
			if (!world->registry.HasComponent<ecs::ParticleEmitter>(emitter.entity)) return false;
			ecs::Burst(world->registry, emitter.entity, count);
			return true;
		});
		// Spawns `count` particles at x, y, looking like the ParticleEmitter on `look`; `owner` (optional) takes them
		// with it when it is destroyed.
		particles.set_function("BurstAt", [this](float x, float y, int count, const EntityRef& look,
		                                         sol::optional<EntityRef> owner)
		{
			if (closing || count <= 0 || !std::isfinite(x + y) || !look.IsValid()) return false;
			if (!world->registry.HasComponent<ecs::ParticleEmitter>(look.entity)) return false;
			PendingOp op;
			op.kind = PendingOp::Kind::ParticleBurst;
			op.look = look.entity;
			op.x = x;
			op.y = y;
			op.count = count;
			op.owner = owner && owner->IsValid() ? owner->entity : ecs::Entity::Null;
			pendingOps.push_back(std::move(op));
			return true;
		});
		particles.set_function("Clear", [this]
		{
			if (closing) return;
			PendingOp op;
			op.kind = PendingOp::Kind::ClearParticles;
			pendingOps.push_back(std::move(op));
		});
		lua["Particles"] = std::move(particles);

		// Animator parameters and state, on an entity that has an Animator component.
		sol::usertype<EntityRef> entityType = lua["Entity"];
		auto animatorOf = [this](const EntityRef& self) -> graphics::Animator*
		{
			return self.IsValid() ? world->registry.TryGetComponent<graphics::Animator>(self.entity) : nullptr;
		};
		entityType["SetFloat"] = [animatorOf](const EntityRef& self, const std::string& name, float value)
		{
			graphics::Animator* animator = animatorOf(self);
			if (animator == nullptr || !std::isfinite(value)) return false;
			graphics::SetFloat(*animator, name, value);
			return true;
		};
		entityType["SetBool"] = [animatorOf](const EntityRef& self, const std::string& name, bool value)
		{
			graphics::Animator* animator = animatorOf(self);
			if (animator == nullptr) return false;
			graphics::SetBool(*animator, name, value);
			return true;
		};
		entityType["SetTrigger"] = [animatorOf](const EntityRef& self, const std::string& name)
		{
			graphics::Animator* animator = animatorOf(self);
			if (animator == nullptr) return false;
			graphics::SetTrigger(*animator, name);
			return true;
		};
		entityType["GetParam"] = [animatorOf](const EntityRef& self, const std::string& name)
		{
			const graphics::Animator* animator = animatorOf(self);
			return animator != nullptr ? graphics::GetParameter(*animator, name) : 0.0f;
		};
		entityType["AnimState"] = [animatorOf](const EntityRef& self)
		{
			const graphics::Animator* animator = animatorOf(self);
			return animator != nullptr ? graphics::CurrentStateName(*animator) : std::string();
		};
	}
} // namespace engine::scripting
