#pragma once

#include "graphics/camera.hpp"
#include "graphics/camerafollow.hpp"

namespace engine::ecs
{
	class Registry;
	class CommandBuffer;
	struct World;
	struct FrameContext;
} // namespace engine::ecs

// Things that go away on their own: a bullet that burns out after two seconds, or one that has left the screen.
// Deaths go through the command buffer, so they apply after the system finishes and a thing that qualifies for both
// is destroyed once.
//
//     registry.Add<ecs::Lifetime>(bullet, ecs::Lifetime{.updates = 120});
//     registry.Add<ecs::KillOutside>(bullet, ecs::KillOutside{.margin = 16.0f});
//
//     scheduler.Add(ecs::Phase::Update, ecs::LifetimeSystem);
//     scheduler.Add(ecs::Phase::Update, ecs::KillOutsideSystem);   // reads the KillArea resource
//
// A Lifetime counts fixed updates, not seconds, so a bullet lives the same number of updates at any time scale.
namespace engine::ecs
{
	// Updates left. The entity is destroyed on the update that takes this to 0, so `updates = 1` lives for one update.
	struct Lifetime
	{
		int updates = 60;
	};

	// The entity is destroyed once its Transform position is more than `margin` world units outside the KillArea.
	struct KillOutside
	{
		float margin = 0.0f;
	};

	// Where KillOutside things may be: a rectangle in world units. A game sets it each update, usually from its camera.
	struct KillArea
	{
		graphics::CameraBounds bounds{};

		// The world rectangle the camera shows.
		[[nodiscard]] static KillArea Of(const graphics::Camera& camera) noexcept
		{
			return {graphics::CameraBounds{camera.position, camera.ViewSize()}};
		}
	};

	// Counts every Lifetime down by one and destroys those that reach 0 (or were already at 0 or below).
	void UpdateLifetimes(Registry& registry, CommandBuffer& commands);

	// Destroys every KillOutside entity with a Transform outside `area` by more than its margin.
	void UpdateKillOutside(Registry& registry, CommandBuffer& commands, const KillArea& area);

	// For a Scheduler, Phase::Update. LifetimeSystem counts down; KillOutsideSystem does nothing until the world
	// has a KillArea resource.
	void LifetimeSystem(World& world, const FrameContext& context);
	void KillOutsideSystem(World& world, const FrameContext& context);
} // namespace engine::ecs
