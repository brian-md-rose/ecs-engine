#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <sol/sol.hpp>

#include "collision/colliders.hpp"
#include "core/json.hpp"
#include "core/random.hpp"
#include "ecs/entity.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "scripting/scriptaudio.hpp"
#include "scripting/scriptcomponent.hpp"
#include "scripting/scriptstate.hpp"

namespace engine::graphics
{
	struct Transform;
}
namespace engine::sequence
{
	class Sequencer;
}
namespace engine::input
{
	struct Input;
}

namespace engine::scripting
{
	// Connects per-entity script instances to a World. Instances are kept outside packed
	// component storage and are removed by ScriptComponent's Registry hooks.
	class ScriptManager final
	{
	public:
		// How long one callback of one script has taken, over the calls counted.
		struct CallbackStats
		{
			std::string asset;
			std::string callback;
			std::uint64_t calls = 0;
			double totalSeconds = 0;
			double maxSeconds = 0;
		};

	private:
		struct Instance
		{
			sol::table table;
			std::string asset;
			bool started = false;
			bool failed = false;
			bool active = true;
			bool collides = false;               // the script defines OnCollision
			bool enters = false;                 // the script defines OnCollisionEnter
			bool exits = false;                  // the script defines OnCollisionExit
			bool global = false;                 // not attached to an entity
			ecs::Entity key = ecs::Entity::Null; // global scripts: the owner of their subscriptions and timers
		};

		ecs::World* world;
		ScriptState state;
		struct Subscription
		{
			std::uint64_t id = 0;
			ecs::Entity owner = ecs::Entity::Null;
			std::string event;
			sol::object handler;
		};
		struct Timer
		{
			std::uint64_t id = 0;
			ecs::Entity owner = ecs::Entity::Null;
			double remaining = 0;
			double interval = 0; // 0: fires once
			sol::object callback;
		};

		std::unordered_map<ecs::Entity, Instance> instances;
		std::vector<std::unique_ptr<Instance>> globals; // scripts not attached to an entity
		std::vector<Subscription> subscriptions;
		std::vector<Timer> timers;
		std::uint64_t nextId = 1;
		ecs::Entity currentOwner =
		    ecs::Entity::Null; // whose callback is running, so subscriptions and timers it makes belong to it
		struct CachedScript
		{
			sol::table table;
			std::optional<std::int64_t> stamp; // AssetSource::Stamp when it was loaded
			std::optional<std::optional<std::int64_t>>
			    pendingStamp; // a newer stamp seen once, waiting to be seen unchanged again
		};
		std::unordered_map<std::string, CachedScript> definitions;
		double reloadInterval = 0; // seconds between checks; 0: hot reload off
		double reloadClock = 0;
		bool profiling = false;
		double slowCallbackSeconds = 0; // warn once per callback slower than this; 0: off
		std::unordered_map<std::string, CallbackStats> callbackStats;
		std::unordered_set<std::string> warnedSlow;
		struct Watch
		{
			std::optional<std::int64_t> stamp;
			std::optional<std::optional<std::int64_t>> pendingStamp; // outer empty: nothing pending yet
		};
		std::unordered_map<std::string, Watch>
		    brokenAssets; // scripts that failed to load; not retried until they change
		void MarkBroken(const std::string& asset);
		collision::ColliderSet colliders;

		// Structural changes a script asks for (adding or removing a component, loading a prefab). A callback runs
		// inside a registry loop, where those are not allowed, so they wait here and are applied at the end of the
		// script system, once the loop is over.
		struct PendingOp
		{
			enum class Kind : std::uint8_t
			{
				AddComponent,
				RemoveComponent,
				SetName,
				ParticleBurst,
				ClearParticles,
				Velocity,
				Prefab,
				MergeComponent,
				SetParent
			};
			Kind kind = Kind::AddComponent;
			ecs::Entity entity = ecs::Entity::Null; // AddComponent, RemoveComponent
			std::string name;                       // component name, or the prefab's asset path
			core::JsonValue json;                   // AddComponent: the component's fields
			bool unparent = false;                  // SetParent: remove the parent (owner is then Null)
			bool placed = false;                    // Prefab: set the root's position
			bool addToVelocity = false;             // Velocity: add x, y to the velocity instead of setting it
			float x = 0;
			float y = 0;
			sol::object onSpawn;                // Prefab: called with the root entity once loaded
			ecs::Entity owner = ecs::Entity::Null; // whose script asked, for timers and events made by onSpawn
			int count = 0;                         // ParticleBurst
			ecs::Entity look = ecs::Entity::Null;  // ParticleBurst: the entity whose ParticleEmitter says how it looks
		};
		std::vector<PendingOp> pendingOps;
		// Applied at the end of Update and after OnCollision callbacks. Timers and script events run inside Update; a
		// ScriptManager::Emit from C++ outside the fixed update waits for the next one.
		void FlushPending();
		// One function per kind of pending op, called by FlushPending. `types` is null when the world has no
		// TypeRegistry (component and prefab ops then do nothing).
		void ApplyAddComponent(const PendingOp& op, const ecs::TypeRegistry* types);
		void ApplyRemoveComponent(const PendingOp& op, const ecs::TypeRegistry* types);
		void ApplyMergeComponent(const PendingOp& op, const ecs::TypeRegistry* types);
		void ApplySetParent(const PendingOp& op);
		void ApplySetName(const PendingOp& op);
		void ApplyVelocity(const PendingOp& op);
		void ApplyParticleBurst(const PendingOp& op);
		void ApplySpawnPrefab(PendingOp& op, const ecs::TypeRegistry* types);
		[[nodiscard]] const ecs::TypeInfo* FindType(const std::string& name) const;
		bool QueueAdd(const ecs::Entity& entity, const std::string& name, const sol::object* fields,
		              PendingOp::Kind kind = PendingOp::Kind::AddComponent);
		bool ChangeVelocity(ecs::Entity entity, float x, float y, bool add);
		bool SetBody(ecs::Entity entity, const sol::table& fields);
		// OnCollisionEnter/Exit: which (receiver, other) pairs were reported touching in the last step, in order.
		struct Touch
		{
			ecs::Entity self = ecs::Entity::Null;
			ecs::Entity other = ecs::Entity::Null;
			[[nodiscard]] bool operator==(const Touch&) const = default;
		};
		struct TouchHash
		{
			[[nodiscard]] std::size_t operator()(const Touch& touch) const noexcept
			{
				const std::size_t a = std::hash<ecs::Entity>{}(touch.self);
				const std::size_t b = std::hash<ecs::Entity>{}(touch.other);
				return a ^ (b + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (a << 6) + (a >> 2));
			}
		};
		std::vector<Touch> touching;
		collision::ColliderSet queryColliders; // for World.Overlap*/Raycast, apart from the one collisions walk
		core::Random rng{1};                    // Random.*; the same seed gives the same numbers
		void BindInputApi();
		void BindRandomApi();
		void BindEffectsApi();
		void BindHierarchyApi();
		void BindGameApi();
		void TickTweens(double dt);
		void BindQueryApi(sol::table& worldApi);
		// Tween.*: one Sequencer per tween, so they run side by side. New ones wait in newTweens until the next tick,
		// because a tween callback can start another. Declared after `state`, so they die before the Lua state does.
		std::vector<std::unique_ptr<sequence::Sequencer>> tweens;
		std::vector<std::unique_ptr<sequence::Sequencer>> newTweens;
		bool ticking = false;    // TickTweens is updating the tweens
		bool stopTweens = false; // Tween.StopAll: drop every tween at the next safe point
		std::function<bool(const std::string&)> sceneLoader;
		std::optional<std::string> pendingScene; // Scene.Load: the last request this pass, run once the pass is over
		ScriptAudio* audioBackend = nullptr; // not owned; null: Lua's Audio does nothing
		bool closing = false; // the destructor is running OnDestroy; world.commands may already be gone
		double deltaSeconds = 0;
		const input::Input* currentInput = nullptr;

		[[nodiscard]] static bool AcceptsApiVersion(const std::string& asset, const sol::table& definition);
		[[nodiscard]] sol::table* Definition(const std::string& asset);
		void Attach(ecs::Entity entity, const ScriptComponent& component);
		void Detach(ecs::Entity entity);
		template <typename... Args>
		void Invoke(ecs::Entity entity, Instance& instance, std::string_view callback, const Args&... args);
		void AttachBroken(ecs::Entity entity, const ScriptComponent& component);
		void DeliverCollisions();
		void RemoveOwned(ecs::Entity owner);
		void Rebuild(ecs::Entity entity, Instance& instance);
		void RecordCallback(const std::string& asset, std::string_view callback, double seconds);
		static bool IsPlainData(const sol::object& value, int depth);
		std::optional<sol::table> SaveInstanceState(ecs::Entity entity, Instance& instance);
		void TickTimers(double dt);
		void Publish(const std::string& event, sol::variadic_args args);
		std::optional<Instance> MakeInstance(const std::string& asset, ecs::Entity entity);
		void Update(const ecs::FrameContext& context);
		void BindApi();

		friend void ScriptSystem(ecs::World&, const ecs::FrameContext&);
		friend void ScriptCollisionSystem(ecs::World&, const ecs::FrameContext&);
		friend void AddScripting(ecs::World&, ecs::Scheduler&);

	public:
		explicit ScriptManager(ecs::World& owner);
		~ScriptManager();
		ScriptManager(const ScriptManager&) = delete;
		ScriptManager& operator=(const ScriptManager&) = delete;
		ScriptManager(ScriptManager&&) = delete;
		ScriptManager& operator=(ScriptManager&&) = delete;

		// Where Lua's `Audio` plays. Not owned: it must outlive the manager's use of it (set nullptr to detach). Without
		// one, Audio.IsAvailable() is false and every other Audio call does nothing.
		void SetAudio(ScriptAudio* backend) noexcept { audioBackend = backend; }
		// What Scene.Load(name) calls once the scripts' pass is over. It returns whether the scene was started. The
		// game owns scene changes (states, fades, saves), so with no loader Scene.Load only logs an error.
		using SceneLoader = std::function<bool(const std::string& name)>;
		void SetSceneLoader(SceneLoader loader) { sceneLoader = std::move(loader); }

		// Reseeds Random.* (same as Lua's Random.Seed). The default seed is 1, so a run is repeatable unless a game says
		// otherwise. The generator is exposed so a game can save and restore it with its other state.
		void SeedRandom(std::uint64_t seed) { rng = core::Random(seed); }
		[[nodiscard]] core::Random& Rng() noexcept { return rng; }

		[[nodiscard]] ScriptState& State() noexcept { return state; }
		[[nodiscard]] std::size_t InstanceCount() const noexcept { return instances.size(); }
		[[nodiscard]] std::size_t SubscriptionCount() const noexcept { return subscriptions.size(); }
		[[nodiscard]] std::size_t TimerCount() const noexcept { return timers.size(); }

		// Loads a script that is not attached to an entity (quest rules, game mode). It gets OnCreate, OnStart and
		// OnFixedUpdate like an entity script, with an invalid `self.entity`. Returns false (logged) if it fails to
		// load.
		bool AddGlobalScript(const std::string& asset);

		// Delivers an event to the scripts' `Events.Subscribe` handlers, as `Events.Publish(name, ...)` does from
		// Lua. For C++ code that wants scripts to react (game events, state changes). Handler errors are logged.
		template <typename... Args> void Emit(const std::string& event, const Args&... args)
		{
			const sol::object events = state.Lua().get<sol::object>("Events");
			if (events.get_type() != sol::type::table)
				return; // the API is bound in the constructor; a script replaced it
			const sol::object publish = events.as<sol::table>().get<sol::object>("Publish");
			std::string error;
			(void)state.Call(publish, error, event, args...); // a failure is logged by the call
		}

		// Hot reload. With it on, every `intervalSeconds` of game time the manager checks whether the AssetSource says
		// a loaded script changed (a changed stamp, seen unchanged on two checks in a row, so a half-written file is
		// not loaded) and reloads it. Meant for development.
		void EnableHotReload(double intervalSeconds = 0.5) noexcept;
		void DisableHotReload() noexcept { reloadInterval = 0; }

		// One check now; returns how many scripts were reloaded.
		std::size_t ReloadChanged();

		// Reloads `asset` now. If the new file fails to load, the old version keeps running and false is returned.
		// Every instance using it is rebuilt: SaveState (if defined) is captured, the old subscriptions and timers are
		// dropped (OnDestroy is not called), a new instance gets OnCreate, then LoadState(saved) if there was saved
		// state. An instance that had started does not get OnStart again; one that had failed starts fresh.
		bool Reload(const std::string& asset);

		// The plain-data state of an entity script, from its SaveState(); nullopt if it has none or it is invalid
		// (booleans, numbers, strings and tables of them only).
		[[nodiscard]] std::optional<sol::table> CaptureState(ecs::Entity entity);
		bool RestoreState(ecs::Entity entity, const sol::table& saved);

		// Callback timing, off by default. A callback slower than `warnSeconds` is logged once (0: no warnings).
		void EnableProfiling(double warnSeconds = 0) noexcept
		{
			profiling = true;
			slowCallbackSeconds = warnSeconds;
		}
		void DisableProfiling() noexcept { profiling = false; }
		[[nodiscard]] std::vector<CallbackStats> Profile() const; // slowest total first
		void ResetProfile()
		{
			callbackStats.clear();
			warnedSlow.clear();
		}
	};

	// Registers the serializable script asset reference. Runtime instance state is never saved.
	void RegisterScriptComponents(ecs::TypeRegistry& types);

	// Adds the manager resource, lifecycle hooks, and one fixed-update system. Call during setup,
	// before adding entities with ScriptComponent.
	void AddScripting(ecs::World& world, ecs::Scheduler& scheduler);
} // namespace engine::scripting
