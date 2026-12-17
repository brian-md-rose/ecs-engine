#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include "ecs/events.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/animation.hpp"
#include "grid/gridactor.hpp"

// Picks the right animation for a GridActor from the way it faces and whether it is standing, walking or
// running. A game fills a GridActorAnimations (a clip per state and facing, cut from its character sheet) and
// adds GridActorAnimationSystem; AnimationSystem then plays whatever was chosen.
namespace engine::grid
{
	// A clip for each way an actor can face.
	struct FacingClips
	{
		graphics::Clip up{};
		graphics::Clip down{};
		graphics::Clip left{};
		graphics::Clip right{};

		[[nodiscard]] const graphics::Clip& For(Direction facing) const noexcept;
	};

	// Component: the clips a GridActor uses. Not saved in scenes (clips come from the game's sheet); fill it when
	// the actor is created. Needs the entity's Animation, and its Sprite to be mirrored.
	struct GridActorAnimations
	{
		FacingClips idle{}; // standing
		FacingClips walk{}; // stepping
		FacingClips run{};  // stepping while running; walk is used if hasRun is false
		bool hasRun = false;
		// Draw Left with the Right clip mirrored (Sprite::flipX), for a sheet that only draws one side.
		bool mirrorLeft = false;
	};

	// The clip for what the actor is doing: idle when standing, otherwise walk or run (run only if there are
	// run clips and the actor is running). A facing of None counts as Down.
	[[nodiscard]] const graphics::Clip& ClipFor(const GridActorAnimations& animations, const GridActor& actor,
	                                                 const GridMotion& motion) noexcept;

	// Whether the Left clips are drawn mirrored from the Right ones for this actor now.
	[[nodiscard]] bool IsMirrored(const GridActorAnimations& animations, const GridActor& actor) noexcept;

	// Plays ClipFor on every entity with a GridActor, GridActorAnimations and Animation, and sets the Sprite's flipX
	// if there is one. Schedule it in LateUpdate before graphics::AnimationSystem. Playing the clip already playing
	// carries on, so it can ask every update.
	void GridActorAnimationSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::grid
