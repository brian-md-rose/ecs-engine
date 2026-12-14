#include "scripting/scriptmanager.hpp"

#include <optional>
#include <string>
#include <utility>

#include "collision/shapes.hpp"
#include "core/log.hpp"
#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
#include "input/names.hpp"

namespace engine::scripting
{
	namespace
	{
		// What Lua sees of an entity: a generation-checked handle. It never owns the entity, and every
		// call checks that the entity is still alive, so a stale reference fails safely.
		struct EntityRef
		{
			ecs::World* world = nullptr;
			ecs::Entity entity = ecs::Entity::Null;
			const bool* closing = nullptr; // the owning manager's shutdown flag

			[[nodiscard]] bool IsValid() const { return world != nullptr && world->registry.IsAlive(entity); }
			void Destroy() const
			{
				// Deferred: the entity goes when the phase's commands are applied, not mid-callback.
				if (IsValid() && !*closing) world->commands.Destroy(entity);
			}
			[[nodiscard]] bool HasTransform() const
			{
				return IsValid() && world->registry.HasComponent<graphics::Transform>(entity);
			}
			[[nodiscard]] float X() const
			{
				if (!HasTransform()) return 0;
				return world->registry.GetComponent<graphics::Transform>(entity).position.x;
			}
			[[nodiscard]] float Y() const
			{
				if (!HasTransform()) return 0;
				return world->registry.GetComponent<graphics::Transform>(entity).position.y;
			}
			[[nodiscard]] bool SetPosition(float x, float y) const
			{
				if (!HasTransform()) return false;
				graphics::Transform& transform = world->registry.GetComponent<graphics::Transform>(entity);
				transform.position = {x, y};
				return true;
			}
			[[nodiscard]] bool Equals(const EntityRef& other) const
			{
				return entity.id == other.entity.id && entity.generation == other.entity.generation;
			}
		};

		void LogScriptError(const std::string& asset, ecs::Entity entity, std::string_view callback,
		                    std::string_view error)
		{
			core::LogError("[LUA ERROR] Script " + asset + ", entity " + std::to_string(entity.id) + ":" +
			               std::to_string(entity.generation) + ", callback " + std::string(callback) + ": " +
			               std::string(error));
		}
	} // namespace

	ScriptManager::ScriptManager(ecs::World& owner) : world(&owner)
	{
		BindApi();
	}

	ScriptManager::~ScriptManager()
	{
		closing = true;
		for (auto& [entity, instance] : instances)
			Invoke(entity, instance, "OnDestroy");
	}

	void ScriptManager::BindApi()
	{
		sol::state& lua = state.Lua();
		lua.new_usertype<EntityRef>("Entity", sol::no_constructor, "IsValid", &EntityRef::IsValid, "Destroy",
		                            &EntityRef::Destroy, "HasTransform", &EntityRef::HasTransform, "X", &EntityRef::X,
		                            "Y", &EntityRef::Y, "SetPosition", &EntityRef::SetPosition,
		                            sol::meta_function::equal_to, &EntityRef::Equals);

		sol::table log = lua.create_table();
		log.set_function("Debug", [](std::string_view message)
		{
			core::LogDebug(message);
		});
		log.set_function("Info", [](std::string_view message)
		{
			core::LogInfo(message);
		});
		log.set_function("Warning", [](std::string_view message)
		{
			core::LogWarning(message);
		});
		log.set_function("Error", [](std::string_view message)
		{
			core::LogError(message);
		});
		lua["Log"] = std::move(log);

		sol::table time = lua.create_table();
		time.set_function("DeltaSeconds", [this]
		{
			return deltaSeconds;
		});
		lua["Time"] = std::move(time);

		sol::table keys = lua.create_table();
		keys.set_function("IsDown", [this](std::string_view name)
		{
			const std::optional<input::Key> key = input::FindKey(name);
			return currentInput != nullptr && key && currentInput->keyboard.IsDown(*key);
		});
		keys.set_function("WasPressed", [this](std::string_view name)
		{
			const std::optional<input::Key> key = input::FindKey(name);
			return currentInput != nullptr && key && currentInput->keyboard.WasPressed(*key);
		});
		lua["Input"] = std::move(keys);
	}

	sol::table* ScriptManager::Definition(const std::string& asset)
	{
		if (const auto found = definitions.find(asset); found != definitions.end()) return &found->second;
		if (brokenAssets.contains(asset)) return nullptr;

		std::string error;
		const std::optional<sol::object> value = state.Evaluate(asset, error);
		if (!value)
		{
			brokenAssets.insert(asset); // already logged; don't read and fail again for every entity
			return nullptr;
		}
		if (!value->is<sol::table>())
		{
			core::LogError("[LUA ERROR] Script " + asset + " must return a table of callbacks");
			brokenAssets.insert(asset);
			return nullptr;
		}
		auto [it, inserted] = definitions.emplace(asset, value->as<sol::table>());
		(void)inserted;
		return &it->second;
	}

	void ScriptManager::AttachBroken(ecs::Entity entity, const ScriptComponent& component)
	{
		// A script that failed to load still gets an entry, marked failed, so it isn't retried every update.
		Instance broken;
		broken.asset = component.asset;
		broken.failed = true;
		instances.emplace(entity, std::move(broken));
	}

	void ScriptManager::Attach(ecs::Entity entity, const ScriptComponent& component)
	{
		if (!component.enabled || component.asset.empty() || instances.contains(entity)) return;
		sol::table* definition = Definition(component.asset);
		if (definition == nullptr)
		{
			AttachBroken(entity, component);
			return;
		}

		sol::state& lua = state.Lua();
		sol::table instance = lua.create_table();
		sol::table metatable = lua.create_table();
		metatable["__index"] = *definition;
		instance[sol::metatable_key] = std::move(metatable);
		instance["entity"] = EntityRef{world, entity, &closing};
		Instance entry;
		entry.table = std::move(instance);
		entry.asset = component.asset;
		const sol::object collision = entry.table.get<sol::object>("OnCollision");
		entry.collides = collision.is<sol::function>();
		const auto [placed, inserted] = instances.emplace(entity, std::move(entry));
		(void)inserted;
		Invoke(entity, placed->second, "OnCreate");
	}

	void ScriptManager::Detach(ecs::Entity entity)
	{
		const auto found = instances.find(entity);
		if (found == instances.end()) return;
		Invoke(entity, found->second, "OnDestroy");
		instances.erase(found);
	}

	template <typename... Args>
	void ScriptManager::Invoke(ecs::Entity entity, Instance& instance, std::string_view callback, const Args&... args)
	{
		if (!instance.table.valid()) return;
		if (instance.failed && callback != "OnDestroy") return;
		const sol::object member = instance.table.get<sol::object>(std::string(callback));
		if (!member.valid() || member == sol::lua_nil) return;
		if (!member.is<sol::function>())
		{
			LogScriptError(instance.asset, entity, callback, "callback must be a function");
			instance.failed = true;
			return;
		}

		std::string error;
		if (!state.Call(member, error, instance.table, args...))
		{
			LogScriptError(instance.asset, entity, callback, error);
			instance.failed = true;
		}
	}

	void ScriptManager::Update(const ecs::FrameContext& context)
	{
		deltaSeconds = context.dt;
		currentInput = context.input;
		world->registry.Each<ScriptComponent>([&](ecs::Entity entity, ScriptComponent& component)
		{
			if (!component.enabled)
			{
				const auto existing = instances.find(entity);
				if (existing != instances.end() && existing->second.active)
				{
					Invoke(entity, existing->second, "OnDisable");
					existing->second.active = false;
				}
				return;
			}
			if (!instances.contains(entity)) Attach(entity, component);
			const auto found = instances.find(entity);
			if (found == instances.end() || found->second.failed) return;
			if (!found->second.active)
			{
				found->second.active = true;
				Invoke(entity, found->second, "OnEnable");
				if (found->second.failed) return;
			}
			if (!found->second.started)
			{
				Invoke(entity, found->second, "OnStart");
				found->second.started = true;
			}
			Invoke(entity, found->second, "OnFixedUpdate", context.dt);
		});
		currentInput = nullptr;
		deltaSeconds = 0;
	}

	void ScriptManager::DeliverCollisions()
	{
		bool anyListener = false;
		for (const auto& [entity, instance] : instances)
			anyListener = anyListener || (instance.collides && !instance.failed && instance.active && instance.started);
		if (!anyListener) return;

		colliders.Collect(world->registry);
		colliders.SortByEntity(); // the same entities always report in the same order
		collision::QueryStats stats;
		auto notify = [&](ecs::Entity self, ecs::Entity other)
		{
			const auto found = instances.find(self);
			if (found == instances.end()) return;
			Instance& instance = found->second;
			if (!instance.collides || instance.failed || !instance.active || !instance.started) return;
			Invoke(self, instance, "OnCollision", EntityRef{world, other, &closing});
		};
		colliders.ForEachOverlap(collision::kAllLayers, collision::kAllLayers, stats, [&](ecs::Entity a, ecs::Entity b)
		{
			notify(a, b);
			notify(b, a);
		});
	}

	void ScriptSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		world.resources.Get<ScriptManager>().Update(context);
	}

	void ScriptCollisionSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		ScriptManager& manager = world.resources.Get<ScriptManager>();
		manager.deltaSeconds = context.dt;
		manager.DeliverCollisions();
		manager.deltaSeconds = 0;
	}

	void RegisterScriptComponents(ecs::TypeRegistry& types)
	{
		types.Register<ScriptComponent>("Script")
		    .Field("asset", &ScriptComponent::asset)
		    .Field("enabled", &ScriptComponent::enabled);
	}

	void AddScripting(ecs::World& world, ecs::Scheduler& scheduler)
	{
		ScriptManager& manager = world.resources.Emplace<ScriptManager>(world);
		world.registry.OnAdd<ScriptComponent>([&manager](ecs::Entity entity, ScriptComponent& component)
		{
			manager.Attach(entity, component);
		});
		world.registry.OnRemove<ScriptComponent>([&manager](ecs::Entity entity, const ScriptComponent&)
		{
			manager.Detach(entity);
		});
		scheduler.Add(ecs::Phase::Update, "Scripts", ScriptSystem);
		scheduler.Add(ecs::Phase::Update, "ScriptCollisions", ScriptCollisionSystem);
	}
} // namespace engine::scripting
