#include "scripting/scriptmanager.hpp"

#include "entityref.hpp"
#include "scripterror.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

#include "collision/physics.hpp"
#include "collision/shapes.hpp"
#include "core/assetsource.hpp"
#include "core/log.hpp"
#include "ecs/name.hpp"
#include "ecs/hierarchy.hpp"
#include "sequence/sequencer.hpp"
#include "ecs/particles.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/typeregistry.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
#include "input/names.hpp"

namespace engine::scripting
{
	namespace
	{
		using detail::EntityRef;
		using detail::LogScriptError;


		constexpr int kMaxJsonDepth = 16;

		// Copies the members of changes into target, going into objects that both have so a nested partial table
		// changes only the fields it names.
		void MergeObjects(core::JsonValue& target, const core::JsonObject& changes)
		{
			for (const auto& [key, value] : changes)
			{
				core::JsonValue* existing = target.Find(key);
				if (existing != nullptr && existing->IsObject() && value.IsObject())
					MergeObjects(*existing, *value.AsObject());
				else target.Set(key, value);
			}
		}

		// A Lua value as JSON, for component fields. A table whose keys are 1..n is an array, any other table is an
		// object with string keys (an empty one is an object). Numbers with no fraction become integers. Functions,
		// userdata, cycles (by depth) and keys that are not strings are refused, with `error` saying why.
		std::optional<core::JsonValue> LuaToJson(const sol::object& value, int depth, std::string& error)
		{
			if (depth > kMaxJsonDepth)
			{
				error = "value nested too deeply (or a table that contains itself)";
				return std::nullopt;
			}
			// If-chain, not a switch: MSVC /Wall flags a switch over sol::type that doesn't list every enumerator.
			const sol::type type = value.get_type();
			if (type == sol::type::boolean) return core::JsonValue(value.as<bool>());
			if (type == sol::type::string) return core::JsonValue(value.as<std::string>());
			if (type == sol::type::number)
			{
				const double number = value.as<double>();
				if (number == std::floor(number) && std::abs(number) < 9.0e15)
					return core::JsonValue(static_cast<std::int64_t>(number));
				return core::JsonValue(number);
			}
			if (type != sol::type::table)
			{
				error = "only booleans, numbers, strings and tables can be component values";
				return std::nullopt;
			}
			const sol::table table = value.as<sol::table>();
			std::size_t count = 0;
			bool onlyIndices = true;
			for (const auto& [key, member] : table)
			{
				(void)member;
				++count;
				if (key.get_type() != sol::type::number)
				{
					onlyIndices = false;
					continue;
				}
				const double index = key.as<double>();
				if (index != std::floor(index) || index < 1 || index > static_cast<double>(table.size()))
					onlyIndices = false;
			}
			if (count > 0 && onlyIndices && count == table.size())
			{
				core::JsonValue array = core::JsonValue::Array();
				for (std::size_t i = 1; i <= count; ++i)
				{
					auto element = LuaToJson(table.get<sol::object>(i), depth + 1, error);
					if (!element) return std::nullopt;
					array.Append(std::move(*element));
				}
				return array;
			}
			core::JsonValue object = core::JsonValue::Object();
			for (const auto& [key, member] : table)
			{
				if (key.get_type() != sol::type::string)
				{
					error = "only string keys are allowed in a component table";
					return std::nullopt;
				}
				auto element = LuaToJson(member, depth + 1, error);
				if (!element) return std::nullopt;
				object.Set(key.as<std::string>(), std::move(*element));
			}
			return object;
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
		for (auto& global : globals)
			Invoke(global->key, *global, "OnDestroy");
	}

	bool ScriptManager::AcceptsApiVersion(const std::string& asset, const sol::table& definition)
	{
		const sol::object declared = definition.get<sol::object>("ApiVersion");
		if (declared.get_type() == sol::type::lua_nil) return true;
		if (declared.is<double>() && declared.as<double>() <= kScriptApiVersion) return true;
		core::LogError("[LUA ERROR] Script " + asset + " needs script API version " +
		               (declared.is<double>() ? std::to_string(declared.as<double>()) : std::string("a non-number")) +
		               "; this build provides " + std::to_string(kScriptApiVersion));
		return false;
	}

	sol::table* ScriptManager::Definition(const std::string& asset)
	{
		if (const auto found = definitions.find(asset); found != definitions.end()) return &found->second.table;
		if (brokenAssets.contains(asset)) return nullptr;

		std::string error;
		const std::optional<sol::object> value = state.Evaluate(asset, error);
		if (!value)
		{
			MarkBroken(asset); // already logged; don't read and fail again for every entity
			return nullptr;
		}
		if (!value->is<sol::table>())
		{
			core::LogError("[LUA ERROR] Script " + asset + " must return a table of callbacks");
			MarkBroken(asset);
			return nullptr;
		}
		if (!AcceptsApiVersion(asset, value->as<sol::table>()))
		{
			MarkBroken(asset);
			return nullptr;
		}
		auto [it, inserted] = definitions.emplace(
		    asset, CachedScript{value->as<sol::table>(), core::Assets().Stamp(asset), std::nullopt});
		(void)inserted;
		return &it->second.table;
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
		std::optional<Instance> entry = MakeInstance(component.asset, entity);
		if (!entry)
		{
			AttachBroken(entity, component);
			return;
		}
		const auto [placed, inserted] = instances.emplace(entity, std::move(*entry));
		(void)inserted;
		Invoke(entity, placed->second, "OnCreate");
	}

	std::optional<ScriptManager::Instance> ScriptManager::MakeInstance(const std::string& asset, ecs::Entity entity)
	{
		const sol::table* definition = Definition(asset);
		if (definition == nullptr) return std::nullopt;
		sol::state& lua = state.Lua();
		sol::table table = lua.create_table();
		sol::table metatable = lua.create_table();
		metatable["__index"] = *definition;
		table[sol::metatable_key] = std::move(metatable);
		table["entity"] = EntityRef{world, entity, &closing};
		Instance entry;
		entry.table = std::move(table);
		entry.asset = asset;
		const sol::object collision = entry.table.get<sol::object>("OnCollision");
		entry.collides = collision.is<sol::function>();
		entry.enters = entry.table.get<sol::object>("OnCollisionEnter").is<sol::function>();
		entry.exits = entry.table.get<sol::object>("OnCollisionExit").is<sol::function>();
		return entry;
	}

	bool ScriptManager::AddGlobalScript(const std::string& asset)
	{
		std::optional<Instance> entry = MakeInstance(asset, ecs::Entity::Null);
		if (!entry) return false;
		// Each global script owns its subscriptions and timers under a key of its own (no real entity has this
		// generation), so reloading or removing one never touches another's.
		entry->global = true;
		entry->key = ecs::Entity{static_cast<std::uint32_t>(globals.size()), 0xFFFFFFFEu};
		globals.push_back(std::make_unique<Instance>(std::move(*entry)));
		Invoke(globals.back()->key, *globals.back(), "OnCreate");
		return true;
	}

	void ScriptManager::Detach(ecs::Entity entity)
	{
		const auto found = instances.find(entity);
		if (found == instances.end()) return;
		Invoke(entity, found->second, "OnDestroy");
		instances.erase(found);
		RemoveOwned(entity);
	}

	template <typename... Args>
	void ScriptManager::Invoke(ecs::Entity entity, Instance& instance, std::string_view callback, const Args&... args)
	{
		if (!instance.table.valid()) return;
		if (instance.failed && callback != "OnDestroy") return;
		const sol::object member = instance.table.get<sol::object>(callback);
		if (!member.valid() || member == sol::lua_nil) return;
		if (!member.is<sol::function>())
		{
			LogScriptError(instance.asset, entity, callback, "callback must be a function");
			instance.failed = true;
			return;
		}

		const bool timed = profiling;
		const auto started = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
		const ecs::Entity previousOwner = currentOwner;
		currentOwner = entity;
		std::string error;
		const bool ok = state.Call(member, error, instance.table, args...);
		currentOwner = previousOwner;
		if (timed)
			RecordCallback(instance.asset, callback,
			               std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
		if (!ok)
		{
			LogScriptError(instance.asset, entity, callback, error);
			instance.failed = true;
		}
	}

	// Used by scriptreload.cpp (OnRestore and OnReload take the saved state table).
	template void ScriptManager::Invoke<sol::table>(ecs::Entity, Instance&, std::string_view, const sol::table&);

	void ScriptManager::Update(const ecs::FrameContext& context)
	{
		if (reloadInterval > 0)
		{
			reloadClock += context.dt;
			if (reloadClock >= reloadInterval)
			{
				reloadClock = 0;
				ReloadChanged();
			}
		}
		deltaSeconds = context.dt;
		currentInput = context.input;
		TickTimers(context.dt);
		for (auto& global : globals)
		{
			if (global->failed) continue;
			if (!global->started)
			{
				Invoke(global->key, *global, "OnStart");
				global->started = true;
			}
			Invoke(global->key, *global, "OnFixedUpdate", context.dt);
		}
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
		FlushPending();
		TickTweens(context.dt);
		currentInput = nullptr;
		deltaSeconds = 0;
		// Last, because a loader normally rebuilds the world and may destroy this manager: nothing here may touch
		// it afterwards. The loader is copied so it can safely replace itself.
		if (pendingScene)
		{
			const std::string scene = std::move(*pendingScene);
			pendingScene.reset();
			// A scene change ends the running tweens: their entities and callbacks belong to the old scene.
			tweens.clear();
			newTweens.clear();
			const SceneLoader loader = sceneLoader;
			if (!loader || !loader(scene)) core::LogError("[LUA ERROR] Scene.Load: could not load \"" + scene + "\"");
		}
	}

	const ecs::TypeInfo* ScriptManager::FindType(const std::string& name) const
	{
		const ecs::TypeRegistry* types = world->resources.TryGet<ecs::TypeRegistry>();
		return types != nullptr ? types->Find(name) : nullptr;
	}

	bool ScriptManager::QueueAdd(const ecs::Entity& entity, const std::string& name, const sol::object* fields,
	                           PendingOp::Kind kind)
	{
		if (closing || !world->registry.IsAlive(entity)) return false;
		if (FindType(name) == nullptr)
		{
			core::LogError("[LUA ERROR] Unknown component \"" + name + "\" (not registered with the TypeRegistry)");
			return false;
		}
		PendingOp op;
		op.kind = kind;
		op.entity = entity;
		op.name = name;
		if (fields == nullptr || fields->get_type() == sol::type::lua_nil)
		{
			op.json = core::JsonValue::Object();
		}
		else if (fields->get_type() == sol::type::table)
		{
			std::string error;
			auto json = LuaToJson(*fields, 0, error);
			if (!json || !json->IsObject())
			{
				core::LogError("[LUA ERROR] Component \"" + name + "\": " +
				               (json ? "the fields must be a table of names to values" : error));
				return false;
			}
			op.json = std::move(*json);
		}
		else
		{
			core::LogError("[LUA ERROR] Component \"" + name + "\": the fields must be a table");
			return false;
		}
		pendingOps.push_back(std::move(op));
		return true;
	}

	bool ScriptManager::ChangeVelocity(ecs::Entity entity, float x, float y, bool add)
	{
		if (!std::isfinite(x) || !std::isfinite(y)) return false;
		if (auto* velocity = world->registry.TryGetComponent<collision::Velocity>(entity))
		{
			velocity->x = add ? velocity->x + x : x;
			velocity->y = add ? velocity->y + y : y;
			return true;
		}
		// No Velocity yet: the calls are kept in order and applied when the scripts' pass ends, so
		// SetVelocity(5, 0) then AddVelocity(1, 0) gives 6.
		if (closing || !world->registry.IsAlive(entity)) return false;
		PendingOp op;
		op.kind = PendingOp::Kind::Velocity;
		op.entity = entity;
		op.x = x;
		op.y = y;
		op.addToVelocity = add;
		pendingOps.push_back(std::move(op));
		return true;
	}

	bool ScriptManager::SetBody(ecs::Entity entity, const sol::table& fields)
	{
		auto* body = world->registry.TryGetComponent<collision::RigidBody>(entity);
		if (body == nullptr)
		{
			const sol::object object = fields; // a new body: unnamed fields keep their defaults
			return QueueAdd(entity, "RigidBody", &object);
		}
		// An existing body: only the fields given change.
		bool ok = true;
		auto number = [&](const char* key, float& target)
		{
			const sol::object value = fields.get<sol::object>(key);
			if (value.get_type() == sol::type::lua_nil) return;
			if (value.get_type() != sol::type::number || !std::isfinite(value.as<double>()))
			{
				core::LogError(std::string("[LUA ERROR] SetBody: ") + key + " must be a number");
				ok = false;
				return;
			}
			target = static_cast<float>(value.as<double>());
		};
		number("gravityScale", body->gravityScale);
		number("drag", body->drag);
		number("bounce", body->bounce);
		number("maxSpeed", body->maxSpeed);
		const sol::object collide = fields.get<sol::object>("collide");
		if (collide.get_type() == sol::type::boolean) body->collide = collide.as<bool>();
		else if (collide.get_type() != sol::type::lua_nil)
		{
			core::LogError("[LUA ERROR] SetBody: collide must be a boolean");
			ok = false;
		}
		return ok;
	}

	void ScriptManager::FlushPending()
	{
		if (pendingOps.empty() || closing) return;
		// What new script code asks for while this runs (OnCreate of a spawned entity) waits for the next pass.
		std::vector<PendingOp> batch;
		batch.swap(pendingOps);
		// Component and prefab ops need the TypeRegistry; effect ops do not.
		const ecs::TypeRegistry* types = world->resources.TryGet<ecs::TypeRegistry>();

		for (PendingOp& op : batch)
		{
			switch (op.kind)
			{
			case PendingOp::Kind::AddComponent:
				ApplyAddComponent(op, types);
				break;
			case PendingOp::Kind::RemoveComponent:
				ApplyRemoveComponent(op, types);
				break;
			case PendingOp::Kind::MergeComponent:
				ApplyMergeComponent(op, types);
				break;
			case PendingOp::Kind::SetParent:
				ApplySetParent(op);
				break;
			case PendingOp::Kind::SetName:
				ApplySetName(op);
				break;
			case PendingOp::Kind::Velocity:
				ApplyVelocity(op);
				break;
			case PendingOp::Kind::ParticleBurst:
				ApplyParticleBurst(op);
				break;
			case PendingOp::Kind::ClearParticles:
				(void)ecs::ClearParticles(world->registry);
				break;
			case PendingOp::Kind::Prefab:
				ApplySpawnPrefab(op, types);
				break;
			}
		}
	}

	void ScriptManager::ApplyAddComponent(const PendingOp& op, const ecs::TypeRegistry* types)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.entity)) return;
		const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
		if (info == nullptr) return;
		const detail::NoEntityIds noIds;
		ecs::Issues issues;
		if (!info->Load(registry, op.entity, op.json, noIds, issues, op.name))
		{
			for (const ecs::Issue& issue : issues.errors)
				core::LogError("[LUA ERROR] Component " + issue.path + ": " + issue.message);
		}
	}

	void ScriptManager::ApplyRemoveComponent(const PendingOp& op, const ecs::TypeRegistry* types)
	{
		ecs::Registry& registry = world->registry;
		const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
		if (info != nullptr && registry.IsAlive(op.entity) && info->Has(registry, op.entity))
			info->Remove(registry, op.entity);
	}

	void ScriptManager::ApplyMergeComponent(const PendingOp& op, const ecs::TypeRegistry* types)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.entity)) return;
		const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
		if (info == nullptr) return;
		const detail::NoEntityIds noIds;
		core::JsonValue merged = core::JsonValue::Object();
		ecs::Issues issues;
		if (info->Has(registry, op.entity) && !info->Save(registry, op.entity, noIds, merged, issues, op.name))
		{
			for (const ecs::Issue& issue : issues.errors)
				core::LogError("[LUA ERROR] Set " + op.name + ": " + issue.message);
			return;
		}
		const core::JsonObject* changes = op.json.AsObject();
		if (changes == nullptr)
		{
			core::LogError("[LUA ERROR] Set " + op.name + ": the fields must be a table of names to values");
			return;
		}
		MergeObjects(merged, *changes);
		ecs::Issues loadIssues;
		if (!info->Load(registry, op.entity, merged, noIds, loadIssues, op.name))
		{
			for (const ecs::Issue& issue : loadIssues.errors)
				core::LogError("[LUA ERROR] Set " + op.name + ": " + issue.message);
		}
	}

	void ScriptManager::ApplySetParent(const PendingOp& op)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.entity)) return;
		if (op.unparent)
		{
			if (registry.HasComponent<ecs::Parent>(op.entity)) registry.Remove<ecs::Parent>(op.entity);
			return;
		}
		if (!registry.IsAlive(op.owner))
		{
			core::LogError("[LUA ERROR] SetParent: the new parent was destroyed before the change was applied");
			return;
		}
		if (ecs::WouldMakeParentLoop(registry, op.entity, op.owner))
		{
			core::LogError("[LUA ERROR] SetParent: that would make an entity its own ancestor");
			return;
		}
		if (auto* link = registry.TryGetComponent<ecs::Parent>(op.entity)) link->entity = op.owner;
		else registry.Add<ecs::Parent>(op.entity, ecs::Parent{op.owner});
	}

	void ScriptManager::ApplySetName(const PendingOp& op)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.entity)) return;
		if (auto* existing = registry.TryGetComponent<ecs::Name>(op.entity)) existing->value = op.name;
		else registry.Add<ecs::Name>(op.entity, ecs::Name{op.name});
	}

	void ScriptManager::ApplyVelocity(const PendingOp& op)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.entity)) return;
		auto* velocity = registry.TryGetComponent<collision::Velocity>(op.entity);
		if (velocity == nullptr) velocity = &registry.Add<collision::Velocity>(op.entity);
		velocity->x = op.addToVelocity ? velocity->x + op.x : op.x;
		velocity->y = op.addToVelocity ? velocity->y + op.y : op.y;
	}

	void ScriptManager::ApplyParticleBurst(const PendingOp& op)
	{
		ecs::Registry& registry = world->registry;
		if (!registry.IsAlive(op.look)) return;
		const auto* look = registry.TryGetComponent<ecs::ParticleEmitter>(op.look);
		if (look == nullptr) return;
		if (!world->resources.Has<ecs::ParticleSettings>())
		{
			core::LogError("[LUA ERROR] Particles.BurstAt: the game has no ParticleSettings resource");
			return;
		}
		const ecs::Entity owner = registry.IsAlive(op.owner) ? op.owner : ecs::Entity::Null;
		(void)ecs::BurstAt(*world, *look, {op.x, op.y}, op.count, owner);
	}

	void ScriptManager::ApplySpawnPrefab(PendingOp& op, const ecs::TypeRegistry* types)
	{
		if (types == nullptr) return;
		ecs::Registry& registry = world->registry;
		const core::JsonResult parsed = core::LoadAssetJson(op.name);
		if (!parsed.value)
		{
			core::LogError("[LUA ERROR] SpawnPrefab " + op.name + ": " + parsed.error.message);
			return;
		}
		const ecs::SceneLoadResult loaded = ecs::LoadScene(registry, *types, *parsed.value);
		if (!loaded.Ok() || loaded.entities.empty())
		{
			for (const ecs::Issue& issue : loaded.issues.errors)
				core::LogError("[LUA ERROR] SpawnPrefab " + op.name + ": " + issue.path + ": " + issue.message);
			return;
		}
		const ecs::Entity root = loaded.entities.front();
		if (op.placed)
		{
			if (auto* transform = registry.TryGetComponent<graphics::Transform>(root))
				transform->position = {op.x, op.y};
		}
		if (op.onSpawn.is<sol::function>())
		{
			const ecs::Entity previousOwner = currentOwner;
			currentOwner = op.owner;
			std::string error;
			if (!state.Call(op.onSpawn, error, EntityRef{world, root, &closing}))
				core::LogError("[LUA ERROR] SpawnPrefab " + op.name + " callback: " + error);
			currentOwner = previousOwner;
		}
	}

	void ScriptManager::DeliverCollisions()
	{
		auto ready = [](const Instance& instance)
		{
			return !instance.failed && instance.active && instance.started;
		};
		bool anyListener = false;
		for (const auto& [entity, instance] : instances)
			anyListener = anyListener || (ready(instance) && (instance.collides || instance.enters || instance.exits));
		if (!anyListener)
		{
			touching.clear();
			return;
		}

		colliders.Collect(world->registry);
		colliders.SortByEntity(); // the same entities always report in the same order
		collision::QueryStats stats;
		const std::unordered_set<Touch, TouchHash> before(touching.begin(), touching.end());
		std::vector<Touch> now; // pairs reported this step, to an instance that wants enter or exit
		auto notify = [&](ecs::Entity self, ecs::Entity other)
		{
			const auto found = instances.find(self);
			if (found == instances.end()) return;
			Instance& instance = found->second;
			if (!ready(instance)) return;
			if (instance.enters || instance.exits)
			{
				now.push_back({self, other});
				if (instance.enters && !before.contains({self, other}))
					Invoke(self, instance, "OnCollisionEnter", EntityRef{world, other, &closing});
			}
			if (instance.collides) Invoke(self, instance, "OnCollision", EntityRef{world, other, &closing});
		};
		colliders.ForEachOverlap(collision::kAllLayers, collision::kAllLayers, stats, [&](ecs::Entity a, ecs::Entity b)
		{
			notify(a, b);
			notify(b, a);
		});

		// Exit: touching last step, not this one. Only to an instance that is still there and ready, and `other` may
		// be gone by now (its handle then reports IsValid false).
		const std::unordered_set<Touch, TouchHash> after(now.begin(), now.end());
		for (const Touch& touch : touching)
		{
			if (after.contains(touch)) continue;
			const auto found = instances.find(touch.self);
			if (found == instances.end() || !ready(found->second) || !found->second.exits) continue;
			Invoke(touch.self, found->second, "OnCollisionExit", EntityRef{world, touch.other, &closing});
		}
		touching = std::move(now);
	}

	void ScriptManager::RemoveOwned(ecs::Entity owner)
	{
		std::erase_if(subscriptions, [owner](const Subscription& s)
		{
			return s.owner == owner;
		});
		std::erase_if(timers, [owner](const Timer& t)
		{
			return t.owner == owner;
		});
	}

	void ScriptManager::Publish(const std::string& event, sol::variadic_args args)
	{
		// Copy the matching handlers first: a handler may subscribe, unsubscribe or publish.
		struct Target
		{
			std::uint64_t id;
			ecs::Entity owner;
			sol::object handler;
		};
		std::vector<Target> targets;
		for (const Subscription& subscription : subscriptions)
			if (subscription.event == event)
				targets.push_back({subscription.id, subscription.owner, subscription.handler});
		std::vector<sol::object> values(args.begin(), args.end());
		for (const Target& entry : targets)
		{
			const bool stillThere =
			    std::any_of(subscriptions.begin(), subscriptions.end(), [target = entry.id](const Subscription& s)
			{
				return s.id == target;
			});
			if (!stillThere) continue; // unsubscribed (or its script destroyed) by an earlier handler
			// What the handler subscribes or schedules belongs to its own script, not to whoever published.
			const ecs::Entity previousOwner = currentOwner;
			currentOwner = entry.owner;
			std::string error;
			const bool ok = state.Call(entry.handler, error, sol::as_args(values));
			currentOwner = previousOwner;
			if (!ok)
			{
				std::string message = "[LUA ERROR] Event \"";
				message += event;
				message += "\" handler: ";
				message += error;
				core::LogError(message);
			}
		}
	}

	void ScriptManager::TickTimers(double dt)
	{
		std::vector<std::uint64_t> due;
		for (Timer& timer : timers)
		{
			timer.remaining -= dt;
			if (timer.remaining <= 0) due.push_back(timer.id);
		}
		for (const std::uint64_t id : due)
		{
			const auto found = std::find_if(timers.begin(), timers.end(), [id](const Timer& t)
			{
				return t.id == id;
			});
			if (found == timers.end()) continue; // cancelled by an earlier timer's callback
			const sol::object callback = found->callback;
			const ecs::Entity owner = found->owner;
			if (found->interval > 0)
				found->remaining = found->interval; // a long stall fires once, not once per missed interval
			else
				timers.erase(found);
			const ecs::Entity previousOwner = currentOwner;
			currentOwner = owner;
			std::string error;
			const bool ok = state.Call(callback, error);
			currentOwner = previousOwner;
			if (ok) continue;
			core::LogError("[LUA ERROR] Timer callback: " + error);
			std::erase_if(timers, [id](const Timer& t)
			{
				return t.id == id;
			}); // don't repeat a failing timer
		}
	}

	void ScriptManager::RecordCallback(const std::string& asset, std::string_view callback, double seconds)
	{
		const std::string key = asset + ":" + std::string(callback);
		CallbackStats& entry = callbackStats[key];
		if (entry.calls == 0)
		{
			entry.asset = asset;
			entry.callback = std::string(callback);
		}
		++entry.calls;
		entry.totalSeconds += seconds;
		entry.maxSeconds = std::max(entry.maxSeconds, seconds);
		if (slowCallbackSeconds > 0 && seconds > slowCallbackSeconds && warnedSlow.insert(key).second)
			core::LogWarning("[LUA SLOW] " + key + " took " + std::to_string(seconds * 1000) + " ms (limit " +
			                 std::to_string(slowCallbackSeconds * 1000) + " ms); not reported again for this callback");
	}

	std::vector<ScriptManager::CallbackStats> ScriptManager::Profile() const
	{
		std::vector<CallbackStats> result;
		result.reserve(callbackStats.size());
		for (const auto& [key, entry] : callbackStats)
			result.push_back(entry);
		std::sort(result.begin(), result.end(), [](const CallbackStats& a, const CallbackStats& b)
		{
			return a.totalSeconds > b.totalSeconds;
		});
		return result;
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
		manager.FlushPending();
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
