#include "scripting/scriptmanager.hpp"

#include <optional>
#include <string>
#include <utility>

#include "core/log.hpp"
#include "ecs/registry.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
#include "input/names.hpp"

namespace engine::scripting
{
	namespace
	{
		struct EntityRef
		{
			ecs::World* world = nullptr;
			ecs::Entity entity = ecs::Entity::Null;

			[[nodiscard]] bool IsValid() const { return world != nullptr && world->registry.IsAlive(entity); }
			void Destroy() const
			{
				if (IsValid()) world->commands.Destroy(entity);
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
		for (auto& [entity, instance] : instances)
			Invoke(entity, instance, "OnDestroy");
	}

	void ScriptManager::BindApi()
	{
		sol::state& lua = state.Lua();
		lua.new_usertype<EntityRef>("Entity", "IsValid", &EntityRef::IsValid, "Destroy", &EntityRef::Destroy,
		                            "HasTransform", &EntityRef::HasTransform, "X", &EntityRef::X, "Y", &EntityRef::Y,
		                            "SetPosition", &EntityRef::SetPosition);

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

		sol::protected_function_result result = state.Lua().safe_script_file(asset);
		if (!result.valid())
		{
			const sol::error error = result;
			core::LogError("[LUA ERROR] Script " + asset + " failed to load: " + error.what());
			return nullptr;
		}
		const sol::object value = result.get<sol::object>();
		if (!value.is<sol::table>())
		{
			core::LogError("[LUA ERROR] Script " + asset + " must return a table of callbacks");
			return nullptr;
		}
		auto [it, inserted] = definitions.emplace(asset, value.as<sol::table>());
		(void)inserted;
		return &it->second;
	}

	void ScriptManager::Attach(ecs::Entity entity, const ScriptComponent& component)
	{
		if (!component.enabled || component.asset.empty() || instances.contains(entity)) return;
		sol::table* definition = Definition(component.asset);
		if (definition == nullptr) return;

		sol::state& lua = state.Lua();
		sol::table instance = lua.create_table();
		sol::table metatable = lua.create_table();
		metatable["__index"] = *definition;
		instance[sol::metatable_key] = std::move(metatable);
		instance["entity"] = EntityRef{world, entity};
		const auto [entry, inserted] = instances.emplace(entity, Instance{std::move(instance), component.asset});
		(void)inserted;
		Invoke(entity, entry->second, "OnCreate");
	}

	void ScriptManager::Detach(ecs::Entity entity)
	{
		const auto found = instances.find(entity);
		if (found == instances.end()) return;
		Invoke(entity, found->second, "OnDestroy");
		instances.erase(found);
	}

	void ScriptManager::Invoke(ecs::Entity entity, Instance& instance, std::string_view callback, double dt)
	{
		if (instance.failed && callback != "OnDestroy") return;
		const sol::object member = instance.table[std::string(callback)];
		if (!member.valid() || member == sol::lua_nil) return;
		if (!member.is<sol::protected_function>())
		{
			LogScriptError(instance.asset, entity, callback, "callback must be a function");
			instance.failed = true;
			return;
		}

		sol::protected_function function = member.as<sol::protected_function>();
		const sol::protected_function_result result =
		    callback == "OnFixedUpdate" ? function(instance.table, dt) : function(instance.table);
		if (!result.valid())
		{
			const sol::error error = result;
			LogScriptError(instance.asset, entity, callback, error.what());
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

	void ScriptSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		world.resources.Get<ScriptManager>().Update(context);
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
	}
} // namespace engine::scripting
