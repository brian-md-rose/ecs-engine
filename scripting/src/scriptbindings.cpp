// The Lua API: ScriptManager::BindApi puts the tables a script sees (Entity, World, Audio, Input, Event and so on)
// into the Lua state. The runtime that calls scripts (attach, update, reload) is in scriptmanager.cpp and
// scriptreload.cpp.
#include "scripting/scriptmanager.hpp"

#include "entityref.hpp"

#include <algorithm>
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
	} // namespace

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
} // namespace engine::scripting
