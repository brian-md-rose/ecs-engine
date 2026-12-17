#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "ecs/events.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/animation.hpp"
#include "graphics/animationsystem.hpp"
#include "graphics/sprite.hpp"
#include "grid/gridactor.hpp"
#include "grid/gridanimation.hpp"

namespace
{
	using namespace engine::grid;
	using engine::graphics::Animation;
	using engine::graphics::Clip;
	using engine::graphics::Sprite;

	Clip MakeClip(int x)
	{
		return Clip{.firstFrame = {x, 0, 16, 16}, .frames = 4, .secondsPerFrame = 0.1f};
	}

	GridActorAnimations MakeAnimations()
	{
		GridActorAnimations animations;
		animations.idle = {MakeClip(0), MakeClip(10), MakeClip(20), MakeClip(30)};
		animations.walk = {MakeClip(100), MakeClip(110), MakeClip(120), MakeClip(130)};
		animations.run = {MakeClip(200), MakeClip(210), MakeClip(220), MakeClip(230)};
		return animations;
	}
} // namespace

TEST_CASE("A standing actor plays the idle clip for the way it faces", "[grid][animation]")
{
	const GridActorAnimations animations = MakeAnimations();
	GridActor actor;
	GridMotion motion;
	actor.facing = Direction::Up;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 0);
	actor.facing = Direction::Down;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 10);
	actor.facing = Direction::Left;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 20);
	actor.facing = Direction::Right;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 30);
	actor.facing = Direction::None;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 10);
}

TEST_CASE("A stepping actor plays walk, or run when it runs and there are run clips", "[grid][animation]")
{
	GridActorAnimations animations = MakeAnimations();
	GridActor actor;
	GridMotion motion;
	actor.facing = Direction::Right;
	motion.stepping = Direction::Right;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 130);

	motion.running = true;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 130); // no run clips declared
	animations.hasRun = true;
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 230);
}

TEST_CASE("A sheet that draws one side mirrors the right clips for left", "[grid][animation]")
{
	GridActorAnimations animations = MakeAnimations();
	animations.mirrorLeft = true;
	GridActor actor;
	GridMotion motion;
	actor.facing = Direction::Left;
	CHECK(IsMirrored(animations, actor));
	CHECK(ClipFor(animations, actor, motion).firstFrame.x == 30);
	actor.facing = Direction::Right;
	CHECK_FALSE(IsMirrored(animations, actor));
}

TEST_CASE("The system switches clips with the actor and keeps a clip that is already playing", "[grid][animation]")
{
	engine::ecs::World world;
	const auto entity = world.registry.Create();
	world.registry.Add<GridActor>(entity, GridActor{});
	world.registry.Add<GridActorAnimations>(entity, MakeAnimations());
	world.registry.Add<Animation>(entity, Animation{});
	world.registry.Add<Sprite>(entity, Sprite{});
	const engine::ecs::FrameContext context{.dt = 1.0 / 60.0};

	GridActorAnimationSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).clip.firstFrame.x == 10);

	world.registry.GetComponent<Animation>(entity).elapsed = 0.25f;
	GridActorAnimationSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).elapsed == 0.25f); // same clip: carries on

	auto& actor = world.registry.GetComponent<GridActor>(entity);
	world.registry.Add<GridMotion>(entity, GridMotion{.stepping = Direction::Down});
	GridActorAnimationSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).clip.firstFrame.x == 110);
	CHECK(world.registry.GetComponent<Animation>(entity).elapsed == 0.0f);

	world.registry.GetComponent<GridActorAnimations>(entity).mirrorLeft = true;
	actor.facing = Direction::Left;
	GridActorAnimationSystem(world, context);
	CHECK(world.registry.GetComponent<Sprite>(entity).flipX);
}

namespace
{
	std::vector<int> g_frames;
	void OnFrame(engine::ecs::World&, const engine::graphics::AnimationFrameChanged& event)
	{
		g_frames.push_back(event.frame);
	}
} // namespace

TEST_CASE("The animation system reports each frame change as an event", "[graphics][animation]")
{
	g_frames.clear();
	engine::ecs::World world;
	world.events.Subscribe<engine::graphics::AnimationFrameChanged>(OnFrame);
	const auto entity = world.registry.Create();
	world.registry.Add<Animation>(entity, Animation{.clip = MakeClip(0), .elapsed = 0.0f});
	world.registry.Add<Sprite>(entity, Sprite{});

	const engine::ecs::FrameContext context{.dt = 0.06}; // elapsed 0.06, 0.12, 0.18, 0.24: never on a frame boundary
	for (int i = 0; i < 4; ++i)
		engine::graphics::AnimationSystem(world, context); 
	world.events.Deliver(world);
	CHECK(g_frames == std::vector<int>{1, 2});
}
