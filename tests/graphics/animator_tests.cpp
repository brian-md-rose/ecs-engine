#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "ecs/component.hpp"
#include "ecs/world.hpp"
#include "graphics/animator.hpp"
#include "graphics/sprite.hpp"

namespace
{
	using namespace engine::graphics;

	Clip ClipAt(int x, bool loop = true)
	{
		return Clip{.firstFrame = {.x = x, .y = 0, .width = 8, .height = 8},
		            .frames = 2,
		            .secondsPerFrame = 0.1f,
		            .loop = loop};
	}

	// idle <-> run on "speed", jump by trigger, jump -> idle once it has played 0.3 s.
	std::shared_ptr<const AnimatorGraph> MakeGraph()
	{
		auto graph = std::make_shared<AnimatorGraph>();
		graph->states = {
		    {.name = "idle",
		     .clip = ClipAt(0),
		     .transitions = {{.to = 2, .conditions = {{"jump", AnimatorOp::Trigger}}},
		                     {.to = 1, .conditions = {{"speed", AnimatorOp::Greater, 0.5f}}}}},
		    {.name = "run",
		     .clip = ClipAt(100),
		     .transitions = {{.to = 0, .conditions = {{"speed", AnimatorOp::Less, 0.5f}}}}},
		    {.name = "jump",
		     .clip = ClipAt(200, false),
		     .transitions = {{.to = 0, .hasExitTime = true, .exitTime = 0.3f}}},
		};
		return graph;
	}

	int gChanges = 0;
	void CountChange(engine::ecs::World&, const AnimatorStateChanged&)
	{
		++gChanges;
	}

	Animator Make()
	{
		return Animator{.graph = MakeGraph()};
	}
} // namespace

static_assert(engine::ecs::Component<Animator>);

TEST_CASE("A new animator starts in the entry state", "[graphics][animator]")
{
	Animator animator = Make();
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "idle");
	CHECK_FALSE(StepAnimator(animator, 0.1f));
	CHECK(animator.stateTime == 0.1f);
}

TEST_CASE("Transitions follow parameters", "[graphics][animator]")
{
	Animator animator = Make();
	StepAnimator(animator, 0.1f);
	SetFloat(animator, "speed", 1.0f);
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "run");
	CHECK(animator.stateTime == 0.0f);
	CHECK_FALSE(StepAnimator(animator, 0.1f));
	SetFloat(animator, "speed", 0.0f);
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "idle");
}

TEST_CASE("A trigger is used up by the transition and the first transition wins", "[graphics][animator]")
{
	Animator animator = Make();
	StepAnimator(animator, 0.1f);
	SetTrigger(animator, "jump");
	SetFloat(animator, "speed", 1.0f); // would also fire idle -> run, but jump is listed first
	StepAnimator(animator, 0.1f);
	CHECK(CurrentStateName(animator) == "jump");
	CHECK(GetParameter(animator, "jump") == 0.0f);
}

TEST_CASE("An exit time holds a transition back", "[graphics][animator]")
{
	Animator animator = Make();
	StepAnimator(animator, 0.1f);
	SetTrigger(animator, "jump");
	StepAnimator(animator, 0.1f);
	CHECK_FALSE(StepAnimator(animator, 0.2f)); // 0.2 s in
	CHECK(CurrentStateName(animator) == "jump");
	CHECK(StepAnimator(animator, 0.2f)); // 0.4 s in
	CHECK(CurrentStateName(animator) == "idle");
}

TEST_CASE("A missing parameter reads as false and bad data is ignored", "[graphics][animator]")
{
	Animator animator = Make();
	CHECK(GetParameter(animator, "nope") == 0.0f);
	CHECK(FindState(*animator.graph, "run") == 1);
	CHECK(FindState(*animator.graph, "fly") == -1);

	Animator empty;
	CHECK_FALSE(StepAnimator(empty, 0.1f));
	CHECK(CurrentStateName(empty).empty());

	auto bad = std::make_shared<AnimatorGraph>();
	bad->states = {{.name = "a", .transitions = {{.to = 9}}}};
	bad->entry = 7;
	Animator broken{.graph = bad};
	CHECK(StepAnimator(broken, 0.1f)); // entry out of range falls back to 0; the bad target is skipped
	CHECK(CurrentStateName(broken) == "a");
}

TEST_CASE("AnimatorSystem plays the state's clip and publishes changes", "[graphics][animator]")
{
	engine::ecs::World world;
	gChanges = 0;
	world.events.Subscribe<AnimatorStateChanged>(CountChange);
	const auto entity = world.registry.Create();
	world.registry.Add<Animator>(entity, Animator{.graph = MakeGraph()});
	world.registry.Add<Animation>(entity, Animation{});
	world.registry.Add<Sprite>(entity, Sprite{});

	engine::ecs::FrameContext context{.dt = 0.1};
	AnimatorSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).clip == ClipAt(0));

	SetFloat(world.registry.GetComponent<Animator>(entity), "speed", 1.0f);
	AnimatorSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).clip == ClipAt(100));
	world.events.Deliver(world);
	CHECK(gChanges == 2);
}

TEST_CASE("Conditions: equal, not equal, false and bools", "[graphics][animator]")
{
	auto graph = std::make_shared<AnimatorGraph>();
	graph->states = {
	    {.name = "a",
	     .clip = ClipAt(0),
	     .transitions = {{.to = 1, .conditions = {{"n", AnimatorOp::Equal, 3.0f}}},
	                     {.to = 2, .conditions = {{"n", AnimatorOp::NotEqual, 0.0f}, {"flag", AnimatorOp::IsFalse}}}}},
	    {.name = "b", .clip = ClipAt(100)},
	    {.name = "c", .clip = ClipAt(200)}};
	Animator animator{.graph = graph};
	StepAnimator(animator, 0.1f);

	SetFloat(animator, "n", 2.0f);
	SetBool(animator, "flag", true);
	CHECK_FALSE(StepAnimator(animator, 0.1f)); // n != 0 but flag is set
	SetBool(animator, "flag", false);
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "c");

	Animator other{.graph = graph};
	StepAnimator(other, 0.1f);
	SetFloat(other, "n", 3.0f);
	CHECK(StepAnimator(other, 0.1f));
	CHECK(CurrentStateName(other) == "b");
}

TEST_CASE("The entry state takes no transition on the update that enters it", "[graphics][animator]")
{
	Animator animator = Make();
	SetFloat(animator, "speed", 1.0f);
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "idle");
	CHECK(StepAnimator(animator, 0.1f));
	CHECK(CurrentStateName(animator) == "run");
}

namespace
{
	// idle, run, hurt; "hit" from any state to hurt (toSelf: restarts), "die" from any state to dead.
	std::shared_ptr<const AnimatorGraph> MakeAnyGraph(bool toSelf)
	{
		auto graph = std::make_shared<AnimatorGraph>();
		graph->states = {
		    {.name = "idle", .clip = ClipAt(0), .transitions = {{.to = 1, .conditions = {{"go", AnimatorOp::IsTrue}}}}},
		    {.name = "run", .clip = ClipAt(100)},
		    {.name = "hurt", .clip = ClipAt(200, false)},
		    {.name = "dead", .clip = ClipAt(300, false)}};
		graph->anyState = {{.to = 3, .conditions = {{"die", AnimatorOp::Trigger}}},
		                   {.to = 2, .conditions = {{"hit", AnimatorOp::Trigger}}, .toSelf = toSelf}};
		return graph;
	}
} // namespace

TEST_CASE("An any-state transition fires from every state and beats the state's own", "[graphics][animator]")
{
	for (std::size_t from : {std::size_t{0}, std::size_t{1}})
	{
		Animator animator{.graph = MakeAnyGraph(false)};
		StepAnimator(animator, 0.1f);
		animator.state = from;
		SetBool(animator, "go", true); // idle -> run would also hold
		SetTrigger(animator, "hit");
		CHECK(StepAnimator(animator, 0.1f));
		CHECK(CurrentStateName(animator) == "hurt");
		CHECK(GetParameter(animator, "hit") == 0.0f);
	}
}

TEST_CASE("An any-state transition listed first wins", "[graphics][animator]")
{
	Animator animator{.graph = MakeAnyGraph(false)};
	StepAnimator(animator, 0.1f);
	SetTrigger(animator, "hit");
	SetTrigger(animator, "die");
	StepAnimator(animator, 0.1f);
	CHECK(CurrentStateName(animator) == "dead");
}

TEST_CASE("An any-state transition into the current state is skipped unless toSelf", "[graphics][animator]")
{
	Animator animator{.graph = MakeAnyGraph(false)};
	StepAnimator(animator, 0.1f);
	SetTrigger(animator, "hit");
	StepAnimator(animator, 0.1f);
	SetTrigger(animator, "hit");
	CHECK_FALSE(StepAnimator(animator, 0.1f));
	CHECK(GetParameter(animator, "hit") == 1.0f); // not used up
	CHECK(animator.stateTime == 0.1f);

	Animator again{.graph = MakeAnyGraph(true)};
	StepAnimator(again, 0.1f);
	SetTrigger(again, "hit");
	StepAnimator(again, 0.1f);
	StepAnimator(again, 0.1f);
	SetTrigger(again, "hit");
	CHECK(StepAnimator(again, 0.1f));
	CHECK(again.stateTime == 0.0f);
	CHECK(CurrentStateName(again) == "hurt");
}

TEST_CASE("Entering a state again restarts its clip", "[graphics][animator]")
{
	engine::ecs::World world;
	const auto entity = world.registry.Create();
	world.registry.Add<Animator>(entity, Animator{.graph = MakeAnyGraph(true)});
	world.registry.Add<Sprite>(entity, Sprite{});
	engine::ecs::FrameContext context{.dt = 0.1};
	AnimatorSystem(world, context);
	CHECK(world.registry.HasComponent<Animation>(entity)); // added for the scene's sake

	SetTrigger(world.registry.GetComponent<Animator>(entity), "hit");
	AnimatorSystem(world, context);
	world.registry.GetComponent<Animation>(entity).elapsed = 0.3f;
	AnimatorSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).elapsed == 0.3f); // carries on without a change

	SetTrigger(world.registry.GetComponent<Animator>(entity), "hit");
	AnimatorSystem(world, context);
	CHECK(world.registry.GetComponent<Animation>(entity).elapsed == 0.0f);
}

TEST_CASE("An Animator with a graph name finds its graph in AnimatorGraphs", "[graphics][animator]")
{
	engine::ecs::World world;
	const auto entity = world.registry.Create();
	world.registry.Add<Animator>(entity, Animator{.graphName = "hero"});
	world.registry.Add<Sprite>(entity, Sprite{});
	engine::ecs::FrameContext context{.dt = 0.1};

	AnimatorSystem(world, context); // no resource, no graph: nothing happens
	CHECK(world.registry.GetComponent<Animator>(entity).graph == nullptr);

	auto& graphs = world.resources.Emplace<AnimatorGraphs>();
	AnimatorSystem(world, context); // resource, but no such graph
	CHECK(world.registry.GetComponent<Animator>(entity).graph == nullptr);

	graphs.Set("hero", MakeGraph());
	AnimatorSystem(world, context);
	CHECK(CurrentStateName(world.registry.GetComponent<Animator>(entity)) == "idle");
	CHECK(world.registry.GetComponent<Animation>(entity).clip == ClipAt(0));
}
