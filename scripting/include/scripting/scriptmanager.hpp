#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <sol/sol.hpp>

#include "collision/colliders.hpp"
#include "ecs/entity.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "scripting/scriptcomponent.hpp"
#include "scripting/scriptstate.hpp"

namespace engine::graphics
{
	struct Transform;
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
		struct Instance
		{
			sol::table table;
			std::string asset;
			bool started = false;
			bool failed = false;
			bool active = true;
			bool collides = false; // the script defines OnCollision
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
		std::unordered_map<std::string, sol::table> definitions;
		std::unordered_set<std::string> brokenAssets; // scripts that failed to load; not retried
		collision::ColliderSet colliders;
		bool closing = false; // the destructor is running OnDestroy; world.commands may already be gone
		double deltaSeconds = 0;
		const input::Input* currentInput = nullptr;

		[[nodiscard]] sol::table* Definition(const std::string& asset);
		void Attach(ecs::Entity entity, const ScriptComponent& component);
		void Detach(ecs::Entity entity);
		template <typename... Args>
		void Invoke(ecs::Entity entity, Instance& instance, std::string_view callback, const Args&... args);
		void AttachBroken(ecs::Entity entity, const ScriptComponent& component);
		void DeliverCollisions();
		void RemoveOwned(ecs::Entity owner);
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

		[[nodiscard]] ScriptState& State() noexcept { return state; }
		[[nodiscard]] std::size_t InstanceCount() const noexcept { return instances.size(); }
		[[nodiscard]] std::size_t SubscriptionCount() const noexcept { return subscriptions.size(); }
		[[nodiscard]] std::size_t TimerCount() const noexcept { return timers.size(); }

		// Loads a script that is not attached to an entity (quest rules, game mode). It gets OnCreate, OnStart and
		// OnFixedUpdate like an entity script, with an invalid `self.entity`. Returns false (logged) if it fails to
		// load.
		bool AddGlobalScript(const std::string& asset);
	};

	// Registers the serializable script asset reference. Runtime instance state is never saved.
	void RegisterScriptComponents(ecs::TypeRegistry& types);

	// Adds the manager resource, lifecycle hooks, and one fixed-update system. Call during setup,
	// before adding entities with ScriptComponent.
	void AddScripting(ecs::World& world, ecs::Scheduler& scheduler);
} // namespace engine::scripting
