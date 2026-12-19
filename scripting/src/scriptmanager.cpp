#include "scripting/scriptmanager.hpp"

#include "entityref.hpp"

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

		std::optional<audio::Bus> BusByName(std::string_view name)
		{
			if (name == "Music") return audio::Bus::Music;
			if (name == "Sfx") return audio::Bus::Sfx;
			if (name == "Ui") return audio::Bus::Ui;
			if (name == "Jingle") return audio::Bus::Jingle;
			if (name == "Voice") return audio::Bus::Voice;
			core::LogError("[LUA ERROR] Audio: no bus named \"" + std::string(name) +
			               "\" (Music, Sfx, Ui, Jingle or Voice)");
			return std::nullopt;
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
		for (auto& global : globals)
			Invoke(global->key, *global, "OnDestroy");
	}

	void ScriptManager::BindApi()
	{
		sol::state& lua = state.Lua();
		lua.new_usertype<EntityRef>(
		    "Entity", sol::no_constructor, "IsValid", &EntityRef::IsValid, "Destroy", &EntityRef::Destroy,
		    "HasTransform", &EntityRef::HasTransform, "X", &EntityRef::X, "Y", &EntityRef::Y, "SetPosition",
		    &EntityRef::SetPosition, sol::meta_function::equal_to, &EntityRef::Equals,
		    // Components by their scene name ("Transform", "Collider", ...), with the fields a scene file would hold.
		    // Adding and removing wait until the scripts' pass is over (see PendingOp), so Has() does not see them yet.
		    "Has",
		    [this](const EntityRef& self, const std::string& name)
		    {
			    const ecs::TypeRegistry* types = world->resources.TryGet<ecs::TypeRegistry>();
			    const ecs::TypeInfo* info = types != nullptr ? types->Find(name) : nullptr;
			    return self.IsValid() && info != nullptr && info->Has(world->registry, self.entity);
		    },
		    "Add",
		    [this](const EntityRef& self, const std::string& name, sol::optional<sol::object> fields)
		    {
			    return self.IsValid() && QueueAdd(self.entity, name, fields ? &*fields : nullptr);
		    },
		    "Remove",
		    [this](const EntityRef& self, const std::string& name)
		    {
			    if (!self.IsValid() || closing || FindType(name) == nullptr) return false;
			    PendingOp op;
			    op.kind = PendingOp::Kind::RemoveComponent;
			    op.entity = self.entity;
			    op.name = name;
			    pendingOps.push_back(std::move(op));
			    return true;
		    },
		    // Physics (collision/physics.hpp). Velocity is in world units per second; a body also needs a RigidBody
		    // (SetBody) and usually a Collider (Add("Collider", ...)) to be moved by the PhysicsSystem.
		    "VX",
		    [this](const EntityRef& self)
		    {
			    const auto* velocity = self.IsValid() ? world->registry.TryGetComponent<collision::Velocity>(self.entity)
			                                          : nullptr;
			    return velocity != nullptr ? velocity->x : 0.0f;
		    },
		    "VY",
		    [this](const EntityRef& self)
		    {
			    const auto* velocity = self.IsValid() ? world->registry.TryGetComponent<collision::Velocity>(self.entity)
			                                          : nullptr;
			    return velocity != nullptr ? velocity->y : 0.0f;
		    },
		    "SetVelocity",
		    [this](const EntityRef& self, float x, float y)
		    {
			    return self.IsValid() && ChangeVelocity(self.entity, x, y, false);
		    },
		    "AddVelocity",
		    [this](const EntityRef& self, float x, float y)
		    {
			    return self.IsValid() && ChangeVelocity(self.entity, x, y, true);
		    },
		    "SetBody",
		    [this](const EntityRef& self, const sol::table& fields)
		    {
			    return self.IsValid() && SetBody(self.entity, fields);
		    },
		    "Contacts",
		    [this](const EntityRef& self, sol::this_state view)
		    {
			    sol::table result = sol::state_view(view).create_table();
			    const auto* contacts =
			        self.IsValid() ? world->registry.TryGetComponent<collision::BodyContacts>(self.entity) : nullptr;
			    result["left"] = contacts != nullptr && contacts->left;
			    result["right"] = contacts != nullptr && contacts->right;
			    result["up"] = contacts != nullptr && contacts->up;
			    result["down"] = contacts != nullptr && contacts->down;
			    return result;
		    },
		    "OnGround",
		    [this](const EntityRef& self)
		    {
			    const auto* contacts =
			        self.IsValid() ? world->registry.TryGetComponent<collision::BodyContacts>(self.entity) : nullptr;
			    return contacts != nullptr && contacts->down;
		    },
		    "InWater",
		    [this](const EntityRef& self)
		    {
			    const auto* water =
			        self.IsValid() ? world->registry.TryGetComponent<collision::Submerged>(self.entity) : nullptr;
			    return water != nullptr && water->inWater;
		    },
		    "WaterDepth",
		    [this](const EntityRef& self)
		    {
			    const auto* water =
			        self.IsValid() ? world->registry.TryGetComponent<collision::Submerged>(self.entity) : nullptr;
			    return water != nullptr ? water->depth : 0.0f;
		    });

		sol::table physics = lua.create_table();
		physics.set_function("Gravity", [this]() -> std::tuple<float, float>
		{
			const auto* physicsWorld = world->resources.TryGet<collision::PhysicsWorld>();
			if (physicsWorld == nullptr) return {0.0f, 0.0f};
			return {physicsWorld->gravityX, physicsWorld->gravityY};
		});
		physics.set_function("SetGravity", [this](float x, float y)
		{
			auto* physicsWorld = world->resources.TryGet<collision::PhysicsWorld>();
			if (physicsWorld == nullptr || !std::isfinite(x) || !std::isfinite(y)) return false;
			physicsWorld->gravityX = x;
			physicsWorld->gravityY = y;
			return true;
		});
		lua["Physics"] = std::move(physics);

		// Audio: plays through the ScriptAudio the game gave (SetAudio). Buses are the mixer groups.
		struct VoiceRef
		{
			audio::VoiceHandle handle;
		};
		lua.new_usertype<VoiceRef>(
		    "Voice", sol::no_constructor, "Stop",
		    [this](const VoiceRef& voice, sol::optional<float> fade)
		    {
			    if (audioBackend != nullptr) audioBackend->StopVoice(voice.handle, std::max(0.0f, fade.value_or(0.0f)));
		    },
		    "Fade",
		    [this](const VoiceRef& voice, float level, sol::optional<float> seconds)
		    {
			    if (audioBackend != nullptr && std::isfinite(level))
				    audioBackend->FadeVoice(voice.handle, level, std::max(0.0f, seconds.value_or(0.0f)));
		    },
		    "IsPlaying",
		    [this](const VoiceRef& voice)
		    {
			    return audioBackend != nullptr && audioBackend->IsVoicePlaying(voice.handle);
		    });

		sol::table audioApi = lua.create_table();
		audioApi.set_function("IsAvailable", [this]
		{
			return audioBackend != nullptr && audioBackend->IsAvailable();
		});
		audioApi.set_function("Play", [this](const std::string& asset, sol::optional<sol::table> options)
		                      -> sol::optional<VoiceRef>
		{
			if (audioBackend == nullptr) return sol::nullopt;
			audio::PlayOptions play;
			if (options)
			{
				const sol::table& given = *options;
				auto number = [&given](const char* key, float& target)
				{
					const sol::object value = given.get<sol::object>(key);
					if (value.get_type() == sol::type::number && std::isfinite(value.as<double>()))
						target = static_cast<float>(value.as<double>());
				};
				auto whole = [&given](const char* key, int& target)
				{
					const sol::object value = given.get<sol::object>(key);
					if (value.get_type() == sol::type::number && std::isfinite(value.as<double>()))
						target = static_cast<int>(std::clamp(value.as<double>(), -1.0e9, 1.0e9));
				};
				number("volume", play.volume);
				number("pitchVariance", play.pitchVariance);
				number("cooldown", play.cooldownSeconds);
				whole("priority", play.priority);
				whole("maxInstances", play.maxInstances);
				if (const sol::object loop = given.get<sol::object>("loop"); loop.get_type() == sol::type::boolean)
					play.loop = loop.as<bool>();
				if (const sol::object key = given.get<sol::object>("limitKey"); key.get_type() == sol::type::number)
				{
					const double value = key.as<double>();
					if (value >= 1 && value < 9.0e15) play.limitKey = static_cast<std::uint64_t>(value);
				}
				if (const sol::object bus = given.get<sol::object>("bus"); bus.get_type() != sol::type::lua_nil)
				{
					const std::optional<audio::Bus> found =
					    bus.get_type() == sol::type::string ? BusByName(bus.as<std::string>()) : std::nullopt;
					if (!found)
					{
						core::LogError("[LUA ERROR] Audio.Play: bus must be one of Music, Sfx, Ui, Jingle, Voice");
						return sol::nullopt;
					}
					play.bus = *found;
				}
			}
			const audio::VoiceHandle handle = audioBackend->Play(asset, play);
			if (!handle) return sol::nullopt;
			return VoiceRef{handle};
		});
		audioApi.set_function("PlayMusic", [this](const std::string& asset, sol::optional<float> fade)
		{
			if (audioBackend == nullptr) return false;
			std::string error;
			if (audioBackend->PlayMusic(asset, std::max(0.0f, fade.value_or(0.0f)), error)) return true;
			core::LogError("[LUA ERROR] Audio.PlayMusic " + asset + ": " + error);
			return false;
		});
		audioApi.set_function("StopMusic", [this](sol::optional<float> fade)
		{
			if (audioBackend != nullptr) audioBackend->StopMusic(std::max(0.0f, fade.value_or(0.0f)));
		});
		audioApi.set_function("IsMusicPlaying", [this]
		{
			return audioBackend != nullptr && audioBackend->IsMusicPlaying();
		});
		audioApi.set_function("SetBusVolume", [this](const std::string& name, float volume)
		{
			const std::optional<audio::Bus> bus = BusByName(name);
			if (audioBackend == nullptr || !bus || !std::isfinite(volume)) return false;
			audioBackend->SetBusVolume(*bus, volume);
			return true;
		});
		audioApi.set_function("BusVolume", [this](const std::string& name)
		{
			const std::optional<audio::Bus> bus = BusByName(name);
			return audioBackend != nullptr && bus ? audioBackend->BusVolume(*bus) : 0.0f;
		});
		audioApi.set_function("FadeBusVolume", [this](const std::string& name, float volume, float seconds)
		{
			const std::optional<audio::Bus> bus = BusByName(name);
			if (audioBackend == nullptr || !bus || !std::isfinite(volume) || !std::isfinite(seconds)) return false;
			audioBackend->FadeBusVolume(*bus, volume, std::max(0.0f, seconds));
			return true;
		});
		audioApi.set_function("SetMasterVolume", [this](float volume)
		{
			if (audioBackend != nullptr && std::isfinite(volume)) audioBackend->SetMasterVolume(volume);
		});
		audioApi.set_function("MasterVolume", [this]
		{
			return audioBackend != nullptr ? audioBackend->MasterVolume() : 0.0f;
		});
		lua["Audio"] = std::move(audioApi);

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
		BindInputApi();
		BindRandomApi();
		BindEffectsApi();
		BindHierarchyApi();
		BindGameApi();

		sol::table script = lua.create_table();
		script["ApiVersion"] = kScriptApiVersion;
		lua["Script"] = std::move(script);

		// Events: named, delivered immediately, in subscription order, to everyone subscribed when Publish was
		// called. A subscription belongs to the script that made it and goes when that script is destroyed.
		sol::table events = lua.create_table();
		events.set_function("Subscribe", [this](const std::string& name, sol::object handler) -> sol::optional<double>
		{
			if (!handler.is<sol::function>()) return sol::nullopt;
			const std::uint64_t id = nextId++;
			subscriptions.push_back({id, currentOwner, name, std::move(handler)});
			return static_cast<double>(id);
		});
		events.set_function("Unsubscribe", [this](double id)
		{
			if (!(id >= 1 && id < 9e15)) return; // not an id we hand out (also rejects NaN)
			const auto target = static_cast<std::uint64_t>(id);
			std::erase_if(subscriptions, [target](const Subscription& s)
			{
				return s.id == target;
			});
		});
		events.set_function("Publish", [this](const std::string& name, sol::variadic_args args)
		{
			Publish(name, args);
		});
		lua["Events"] = std::move(events);

		// Timers: seconds of game time (they stop with the fixed update), owned like subscriptions.
		sol::table timer = lua.create_table();
		auto addTimer = [this](double seconds, sol::object callback, double interval) -> sol::optional<double>
		{
			if (!callback.is<sol::function>() || !(seconds >= 0)) return sol::nullopt;
			const std::uint64_t id = nextId++;
			timers.push_back({id, currentOwner, seconds, interval, std::move(callback)});
			return static_cast<double>(id);
		};
		timer.set_function("After", [addTimer](double seconds, sol::object callback)
		{
			return addTimer(seconds, std::move(callback), 0);
		});
		timer.set_function("Every", [addTimer](double seconds, sol::object callback) -> sol::optional<double>
		{
			if (!(seconds > 0)) return sol::nullopt;
			return addTimer(seconds, std::move(callback), seconds);
		});
		timer.set_function("Cancel", [this](double id)
		{
			if (!(id >= 1 && id < 9e15)) return;
			const auto target = static_cast<std::uint64_t>(id);
			std::erase_if(timers, [target](const Timer& t)
			{
				return t.id == target;
			});
		});
		lua["Timer"] = std::move(timer);

		sol::table worldApi = lua.create_table();
		worldApi.set_function("Find", [this](const std::string& name) -> sol::optional<EntityRef>
		{
			sol::optional<EntityRef> found;
			world->registry.Each<ecs::Name>([&](ecs::Entity entity, const ecs::Name& value)
			{
				if (!found && value.value == name) found = EntityRef{world, entity, &closing};
			});
			return found;
		});
		// Spawning. Both return at once; the components and the prefab's entities arrive when the scripts' pass ends
		// (Spawn's entity exists now, so it can be kept and used, but is empty until then).
		worldApi.set_function("Spawn", [this](sol::optional<sol::table> definition) -> sol::optional<EntityRef>
		{
			if (closing) return sol::nullopt;
			if (world->resources.TryGet<ecs::TypeRegistry>() == nullptr)
			{
				core::LogError("[LUA ERROR] World.Spawn needs an ecs::TypeRegistry resource in the world");
				return sol::nullopt;
			}
			const ecs::Entity entity = world->registry.Create();
			const EntityRef ref{world, entity, &closing};
			if (!definition) return ref;
			const sol::table& def = *definition;

			if (const sol::object name = def.get<sol::object>("name"); name.get_type() == sol::type::string)
			{
				PendingOp op;
				op.kind = PendingOp::Kind::SetName;
				op.entity = entity;
				op.name = name.as<std::string>();
				pendingOps.push_back(std::move(op));
			}
			// x and y are a shortcut for Transform.position.
			const sol::object x = def.get<sol::object>("x");
			const sol::object y = def.get<sol::object>("y");
			const bool placed = x.get_type() == sol::type::number || y.get_type() == sol::type::number;
			const sol::object components = def.get<sol::object>("components");
			bool placedHandled = false;
			if (components.get_type() == sol::type::table)
			{
				for (const auto& [key, fields] : components.as<sol::table>())
				{
					if (key.get_type() != sol::type::string) continue;
					const std::string name = key.as<std::string>();
					if (placed && name == "Transform" && fields.get_type() == sol::type::table)
					{
						// Merge the shortcut into the Transform the script wrote.
						sol::table merged = state.Lua().create_table();
						for (const auto& [field, value] : fields.as<sol::table>())
							merged[field] = value;
						sol::table position = state.Lua().create_table();
						position["x"] = x.get_type() == sol::type::number ? x.as<double>() : 0.0;
						position["y"] = y.get_type() == sol::type::number ? y.as<double>() : 0.0;
						merged["position"] = position;
						const sol::object mergedObject = merged;
						(void)QueueAdd(entity, name, &mergedObject);
						placedHandled = true;
						continue;
					}
					(void)QueueAdd(entity, name, &fields);
				}
			}
			if (placed && !placedHandled)
			{
				sol::table transform = state.Lua().create_table();
				sol::table position = state.Lua().create_table();
				position["x"] = x.get_type() == sol::type::number ? x.as<double>() : 0.0;
				position["y"] = y.get_type() == sol::type::number ? y.as<double>() : 0.0;
				transform["position"] = position;
				const sol::object transformObject = transform;
				(void)QueueAdd(entity, "Transform", &transformObject);
			}
			return ref;
		});
		worldApi.set_function("SpawnPrefab",
		                      [this](const std::string& asset, sol::optional<double> x, sol::optional<double> y,
		                             sol::optional<sol::object> onSpawn)
		{
			if (closing || asset.empty()) return false;
			if (world->resources.TryGet<ecs::TypeRegistry>() == nullptr)
			{
				core::LogError("[LUA ERROR] World.SpawnPrefab needs an ecs::TypeRegistry resource in the world");
				return false;
			}
			PendingOp op;
			op.kind = PendingOp::Kind::Prefab;
			op.name = asset;
			op.placed = x.has_value() || y.has_value();
			op.x = static_cast<float>(x.value_or(0.0));
			op.y = static_cast<float>(y.value_or(0.0));
			if (onSpawn && onSpawn->is<sol::function>()) op.onSpawn = *onSpawn;
			op.owner = currentOwner;
			pendingOps.push_back(std::move(op));
			return true;
		});
		BindQueryApi(worldApi);
		lua["World"] = std::move(worldApi);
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
		sol::table* definition = Definition(asset);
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
		const ecs::TypeRegistry* types = world->resources.TryGet<ecs::TypeRegistry>();
		// Component and prefab ops need the TypeRegistry; effect ops do not.
		const detail::NoEntityIds noIds;
		ecs::Registry& registry = world->registry;

		for (PendingOp& op : batch)
		{
			switch (op.kind)
			{
			case PendingOp::Kind::AddComponent:
			{
				if (!registry.IsAlive(op.entity)) break;
				const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
				if (info == nullptr) break;
				ecs::Issues issues;
				if (!info->Load(registry, op.entity, op.json, noIds, issues, op.name))
				{
					for (const ecs::Issue& issue : issues.errors)
						core::LogError("[LUA ERROR] Component " + issue.path + ": " + issue.message);
				}
				break;
			}
			case PendingOp::Kind::RemoveComponent:
			{
				const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
				if (info != nullptr && registry.IsAlive(op.entity) && info->Has(registry, op.entity))
					info->Remove(registry, op.entity);
				break;
			}
			case PendingOp::Kind::MergeComponent:
			{
				if (!registry.IsAlive(op.entity)) break;
				const ecs::TypeInfo* info = types != nullptr ? types->Find(op.name) : nullptr;
				if (info == nullptr) break;
				core::JsonValue merged = core::JsonValue::Object();
				ecs::Issues issues;
				if (info->Has(registry, op.entity) && !info->Save(registry, op.entity, noIds, merged, issues, op.name))
				{
					for (const ecs::Issue& issue : issues.errors)
						core::LogError("[LUA ERROR] Set " + op.name + ": " + issue.message);
					break;
				}
				const core::JsonObject* changes = op.json.AsObject();
				if (changes == nullptr)
				{
					core::LogError("[LUA ERROR] Set " + op.name + ": the fields must be a table of names to values");
					break;
				}
				MergeObjects(merged, *changes);
				ecs::Issues loadIssues;
				if (!info->Load(registry, op.entity, merged, noIds, loadIssues, op.name))
				{
					for (const ecs::Issue& issue : loadIssues.errors)
						core::LogError("[LUA ERROR] Set " + op.name + ": " + issue.message);
				}
				break;
			}
			case PendingOp::Kind::SetParent:
			{
				if (!registry.IsAlive(op.entity)) break;
				if (op.unparent)
				{
					if (registry.HasComponent<ecs::Parent>(op.entity)) registry.Remove<ecs::Parent>(op.entity);
					break;
				}
				if (!registry.IsAlive(op.owner))
				{
					core::LogError("[LUA ERROR] SetParent: the new parent was destroyed before the change was applied");
					break;
				}
				// Refuse a cycle: the new parent must not be the entity or sit under it.
				// (Bounded, in case the data already holds a loop that does not pass through the entity.)
				bool cycle = false;
				std::size_t steps = 0;
				for (ecs::Entity up = op.owner; registry.IsAlive(up); ++steps)
				{
					if (steps > 10000)
					{
						cycle = true;
						break;
					}
					if (up == op.entity)
					{
						cycle = true;
						break;
					}
					const auto* link = registry.TryGetComponent<ecs::Parent>(up);
					if (link == nullptr) break;
					up = link->entity;
				}
				if (cycle)
				{
					core::LogError("[LUA ERROR] SetParent: that would make an entity its own ancestor");
					break;
				}
				if (auto* link = registry.TryGetComponent<ecs::Parent>(op.entity)) link->entity = op.owner;
				else registry.Add<ecs::Parent>(op.entity, ecs::Parent{op.owner});
				break;
			}
			case PendingOp::Kind::SetName:
			{
				if (!registry.IsAlive(op.entity)) break;
				if (auto* existing = registry.TryGetComponent<ecs::Name>(op.entity)) existing->value = op.name;
				else registry.Add<ecs::Name>(op.entity, ecs::Name{op.name});
				break;
			}
			case PendingOp::Kind::Velocity:
			{
				if (!registry.IsAlive(op.entity)) break;
				auto* velocity = registry.TryGetComponent<collision::Velocity>(op.entity);
				if (velocity == nullptr) velocity = &registry.Add<collision::Velocity>(op.entity);
				velocity->x = op.addToVelocity ? velocity->x + op.x : op.x;
				velocity->y = op.addToVelocity ? velocity->y + op.y : op.y;
				break;
			}
			case PendingOp::Kind::ParticleBurst:
			{
				if (!registry.IsAlive(op.look)) break;
				const auto* look = registry.TryGetComponent<ecs::ParticleEmitter>(op.look);
				if (look == nullptr) break;
				if (!world->resources.Has<ecs::ParticleSettings>())
				{
					core::LogError("[LUA ERROR] Particles.BurstAt: the game has no ParticleSettings resource");
					break;
				}
				const ecs::Entity owner = registry.IsAlive(op.owner) ? op.owner : ecs::Entity::Null;
				(void)ecs::BurstAt(*world, *look, {op.x, op.y}, op.count, owner);
				break;
			}
			case PendingOp::Kind::ClearParticles:
				(void)ecs::ClearParticles(registry);
				break;
			case PendingOp::Kind::Prefab:
			{
				if (types == nullptr) break;
				const core::JsonResult parsed = core::LoadAssetJson(op.name);
				if (!parsed.value)
				{
					core::LogError("[LUA ERROR] SpawnPrefab " + op.name + ": " + parsed.error.message);
					break;
				}
				const ecs::SceneLoadResult loaded = ecs::LoadScene(registry, *types, *parsed.value);
				if (!loaded.Ok() || loaded.entities.empty())
				{
					for (const ecs::Issue& issue : loaded.issues.errors)
						core::LogError("[LUA ERROR] SpawnPrefab " + op.name + ": " + issue.path + ": " + issue.message);
					break;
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
				break;
			}
			}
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
			if (!ok) core::LogError("[LUA ERROR] Event \"" + event + "\" handler: " + error);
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

	void ScriptManager::EnableHotReload(double intervalSeconds) noexcept
	{
		reloadInterval = intervalSeconds > 0 ? intervalSeconds : 0.5;
		reloadClock = 0;
	}

	void ScriptManager::MarkBroken(const std::string& asset)
	{
		brokenAssets[asset] = Watch{core::Assets().Stamp(asset), std::nullopt};
	}

	std::size_t ScriptManager::ReloadChanged()
	{
		std::vector<std::string> changed;
		// A changed stamp that is then seen unchanged on the next check means the write has finished.
		auto look = [&changed](const std::string& asset, std::optional<std::int64_t>& stamp,
		                       std::optional<std::optional<std::int64_t>>& pending)
		{
			const std::optional<std::int64_t> now = core::Assets().Stamp(asset);
			if (now == stamp)
			{
				pending.reset();
				return;
			}
			if (pending.has_value() && *pending == now)
				changed.push_back(asset);
			else
				pending = now;
		};
		for (auto& [asset, definition] : definitions)
			look(asset, definition.stamp, definition.pendingStamp);
		// Scripts that failed to load are watched too: fix the typo, save, and the entities using it start working.
		for (auto& [asset, watch] : brokenAssets)
			look(asset, watch.stamp, watch.pendingStamp);
		std::size_t reloaded = 0;
		for (const std::string& asset : changed)
			if (Reload(asset)) ++reloaded;
		return reloaded;
	}

	// Plain data only: booleans, numbers, strings, and tables of them (so it can go into a save file). Depth-limited,
	// which also rejects a table that contains itself.
	bool ScriptManager::IsPlainData(const sol::object& value, int depth)
	{
		// Checked with a work list, not recursion: each nested table would otherwise sit on the Lua stack (which has
		// only a few free slots in a C function), and 16 levels overran it. Depth and node count are capped, which
		// also rejects a table that contains itself and a shared sub-table that is expanded once per path.
		constexpr int kMaxDepth = 16;
		constexpr std::size_t kMaxTables = 10000;
		auto scalar = [](const sol::object& item)
		{
			const sol::type type = item.get_type();
			return type == sol::type::lua_nil || type == sol::type::boolean || type == sol::type::number ||
			       type == sol::type::string;
		};
		if (scalar(value)) return true;
		if (value.get_type() != sol::type::table) return false;

		std::vector<std::pair<sol::table, int>> pending;
		pending.emplace_back(value.as<sol::table>(), depth);
		std::size_t visited = 0;
		while (!pending.empty())
		{
			// NOLINTNEXTLINE(misc-const-correctness)
			sol::table table = std::move(pending.back().first);
			const int level = pending.back().second; // not a structured binding: older Clang can't capture those
			pending.pop_back();
			if (level > kMaxDepth || ++visited > kMaxTables) return false;
			bool ok = true;
			table.for_each([&](const sol::object& key, const sol::object& item)
			{
				if (!ok) return;
				const sol::type keyType = key.get_type();
				if (keyType != sol::type::string && keyType != sol::type::number)
					ok = false;
				else if (item.get_type() == sol::type::table)
					pending.emplace_back(item.as<sol::table>(), level + 1);
				else if (!scalar(item))
					ok = false;
			});
			if (!ok) return false;
		}
		return true;
	}

	std::optional<sol::table> ScriptManager::CaptureState(ecs::Entity entity)
	{
		const auto found = instances.find(entity);
		if (found == instances.end() || found->second.failed) return std::nullopt;
		Instance& instance = found->second;
		return SaveInstanceState(entity, instance);
	}

	std::optional<sol::table> ScriptManager::SaveInstanceState(ecs::Entity entity, Instance& instance)
	{
		const sol::object save = instance.table.get<sol::object>("SaveState");
		if (!save.is<sol::function>()) return std::nullopt;
		std::string error;
		const ecs::Entity previousOwner = currentOwner;
		currentOwner = instance.global ? instance.key : entity; // anything SaveState subscribes belongs to the script
		const std::optional<sol::object> value = state.CallReturning(save, error, instance.table);
		currentOwner = previousOwner;
		if (!value)
		{
			LogScriptError(instance.asset, entity, "SaveState", error);
			return std::nullopt;
		}
		if (!value->is<sol::table>() || !IsPlainData(*value, 0))
		{
			LogScriptError(
			    instance.asset, entity, "SaveState",
			    "must return a table of booleans, numbers, strings and tables (no functions, entities or cycles)");
			return std::nullopt;
		}
		return value->as<sol::table>();
	}

	bool ScriptManager::RestoreState(ecs::Entity entity, const sol::table& saved)
	{
		const auto found = instances.find(entity);
		if (found == instances.end() || found->second.failed) return false;
		Invoke(entity, found->second, "LoadState", saved);
		return !found->second.failed;
	}

	// Replaces an instance's table with a new one made from the (already reloaded) definition.
	void ScriptManager::Rebuild(ecs::Entity entity, Instance& instance)
	{
		std::optional<sol::table> saved;
		if (!instance.failed && instance.table.valid()) saved = SaveInstanceState(entity, instance);
		RemoveOwned(entity);
		const bool wasStarted = instance.started && !instance.failed;
		const bool wasActive = instance.active;
		std::optional<Instance> fresh = MakeInstance(instance.asset, instance.global ? ecs::Entity::Null : entity);
		if (!fresh) return; // can't happen: the definition was just stored
		fresh->global = instance.global;
		fresh->key = instance.key;
		instance = std::move(*fresh);
		instance.started = wasStarted;
		instance.active = wasActive;
		Invoke(entity, instance, "OnCreate");
		if (saved && !instance.failed) Invoke(entity, instance, "LoadState", *saved);
	}

	bool ScriptManager::Reload(const std::string& asset)
	{
		// Read the stamp before the file: a write that lands after this makes the stamp differ next check, so it is
		// picked up instead of being recorded as already loaded.
		const std::optional<std::int64_t> stampBefore = core::Assets().Stamp(asset);
		std::string error;
		const std::optional<sol::object> value = state.Evaluate(asset, error);
		if (!value || !value->is<sol::table>() || !AcceptsApiVersion(asset, value->as<sol::table>()))
		{
			if (value && !value->is<sol::table>())
				core::LogError("[LUA ERROR] Script " + asset + " must return a table of callbacks");
			core::LogError("[LUA] Reload of " + asset + " failed; the old version keeps running");
			if (const auto it = definitions.find(asset); it != definitions.end())
				it->second.stamp = stampBefore; // don't retry until the file changes again
			else
				MarkBroken(asset);
			return false;
		}
		definitions[asset] = CachedScript{value->as<sol::table>(), stampBefore, std::nullopt};
		brokenAssets.erase(asset);
		core::LogInfo("[LUA] Reloaded " + asset);
		// Rebuilding runs script callbacks. Nothing a script can call adds to `instances` or `globals` (entities are
		// only destroyed through the deferred command buffer, and AddGlobalScript is C++ only), so iterating is safe.
		for (auto& [entity, instance] : instances)
			if (instance.asset == asset) Rebuild(entity, instance);
		for (auto& global : globals)
			if (global->asset == asset) Rebuild(global->key, *global);
		return true;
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
