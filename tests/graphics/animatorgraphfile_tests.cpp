#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "core/json.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/registry.hpp"
#include "ecs/scene.hpp"
#include "ecs/world.hpp"
#include "graphics/animatorgraphfile.hpp"
#include "graphics/sprite.hpp"

namespace
{
	using namespace engine::graphics;
	using engine::core::JsonValue;
	using engine::core::ParseJson;

	JsonValue Parse(const char* text)
	{
		auto result = ParseJson(text);
		REQUIRE(result.value.has_value());
		return *result.value;
	}

	std::optional<Clip> Resolve(std::string_view name, float seconds, bool loop)
	{
		if (name != "hero_idle") return std::nullopt;
		return Clip{.firstFrame = {.x = 8, .y = 0, .width = 16, .height = 16},
		            .frames = 4,
		            .secondsPerFrame = seconds,
		            .loop = loop};
	}

	bool HasError(const AnimatorGraphResult& result, std::string_view text)
	{
		return std::ranges::any_of(result.errors, [text](const std::string& e)
		{
			return e.find(text) != std::string::npos;
		});
	}

	constexpr const char* kGraph = R"({
	  "entry": "idle",
	  "states": [
	    {"name": "idle", "clip": {"sprite": "hero_idle", "secondsPerFrame": 0.2},
	     "transitions": [{"to": "run", "when": [{"parameter": "speed", "op": "greater", "value": 0.5}]}]},
	    {"name": "run", "clip": {"firstFrame": {"x": 0, "y": 32, "width": 16, "height": 16}, "frames": 6},
	     "transitions": [{"to": "idle", "when": [{"parameter": "speed", "op": "less", "value": 0.5}]}]},
	    {"name": "hurt", "clip": {"sprite": "hero_idle", "loop": false},
	     "transitions": [{"to": "idle", "exitTime": 0.4}]}
	  ],
	  "anyState": [{"to": "hurt", "when": [{"parameter": "hit", "op": "trigger"}], "toSelf": true}]
	})";
} // namespace

TEST_CASE("A graph file builds states, clips, transitions and any-state transitions", "[graphics][animator]")
{
	const auto result = ParseAnimatorGraph(Parse(kGraph), Resolve);
	REQUIRE(result.errors.empty());
	REQUIRE(result.graph != nullptr);
	const AnimatorGraph& graph = *result.graph;
	REQUIRE(graph.states.size() == 3);
	CHECK(graph.entry == 0);
	CHECK(graph.states[0].clip.frames == 4);
	CHECK(graph.states[0].clip.secondsPerFrame == 0.2f);
	CHECK(graph.states[1].clip.firstFrame.y == 32);
	CHECK(graph.states[1].clip.frames == 6);
	CHECK(graph.states[1].clip.secondsPerFrame == 0.125f);
	CHECK_FALSE(graph.states[2].clip.loop);
	REQUIRE(graph.states[0].transitions.size() == 1);
	CHECK(graph.states[0].transitions[0].to == 1);
	CHECK(graph.states[0].transitions[0].conditions[0].op == AnimatorOp::Greater);
	CHECK(graph.states[0].transitions[0].conditions[0].value == 0.5f);
	CHECK(graph.states[2].transitions[0].hasExitTime);
	CHECK(graph.states[2].transitions[0].exitTime == 0.4f);
	REQUIRE(graph.anyState.size() == 1);
	CHECK(graph.anyState[0].to == 2);
	CHECK(graph.anyState[0].toSelf);
	CHECK(graph.anyState[0].conditions[0].op == AnimatorOp::Trigger);
}

TEST_CASE("A graph from a file runs like one built in code", "[graphics][animator]")
{
	const auto result = ParseAnimatorGraph(Parse(kGraph), Resolve);
	REQUIRE(result.graph != nullptr);
	Animator animator{.graph = result.graph};
	StepAnimator(animator, 0.1f);
	SetFloat(animator, "speed", 1.0f);
	StepAnimator(animator, 0.1f);
	CHECK(CurrentStateName(animator) == "run");
	SetTrigger(animator, "hit");
	StepAnimator(animator, 0.1f);
	CHECK(CurrentStateName(animator) == "hurt");
}

TEST_CASE("Entry names a state; a missing one is the first", "[graphics][animator]")
{
	const auto result = ParseAnimatorGraph(
	    Parse(R"({"entry": "b", "states": [{"name": "a", "clip": {"firstFrame": {"width": 1, "height": 1}}},
	                                       {"name": "b", "clip": {"firstFrame": {"width": 1, "height": 1}}}]})"));
	REQUIRE(result.graph != nullptr);
	CHECK(result.graph->entry == 1);
}

TEST_CASE("Every problem in a graph file is reported with where it is", "[graphics][animator]")
{
	const auto result = ParseAnimatorGraph(Parse(R"({
	  "states": [
	    {"name": "a", "clip": {"sprite": "nobody"}, "transitions": [{"to": "zzz"}]},
	    {"name": "a", "clip": {"frames": 2},
	     "transitions": [{"to": "a", "when": [{"parameter": "x", "op": "bigger"}], "toSelf": true}]},
	    {"name": "c", "clip": {"firstFrame": {"width": 1, "height": 1}, "framez": 2}}
	  ],
	  "anyState": [{"to": "a", "exittime": 1}],
	  "entry": "nope"
	})"),
	                                       Resolve);
	CHECK(result.graph == nullptr);
	CHECK(HasError(result, "states[0].clip.sprite: no sprite called \"nobody\""));
	CHECK(HasError(result, "states[0].transitions[0].to: no state called \"zzz\""));
	CHECK(HasError(result, "states[1].name: state \"a\" is defined twice"));
	CHECK(HasError(result, "states[1].clip: give either"));
	CHECK(HasError(result, "states[1].transitions[0].when[0].op"));
	CHECK(HasError(result, "states[1].transitions[0]: unknown key \"toSelf\"")); // only for anyState
	CHECK(HasError(result, "states[2].clip: unknown key \"framez\""));
	CHECK(HasError(result, "anyState[0]: unknown key \"exittime\""));
	CHECK(HasError(result, "entry: expected the name of a state"));
}

TEST_CASE("A sprite clip with no resolver, and a graph with no states, are errors", "[graphics][animator]")
{
	CHECK(HasError(ParseAnimatorGraph(Parse(R"({"states": [{"name": "a", "clip": {"sprite": "hero_idle"}}]})")),
	               "no sprite library"));
	CHECK(HasError(ParseAnimatorGraph(Parse(R"({"states": []})")), "states: expected a non-empty array"));
	CHECK(HasError(ParseAnimatorGraph(Parse("[]")), "graph: expected an object"));
}

TEST_CASE("A missing graph file is an error that names the file", "[graphics][animator]")
{
	const auto result = LoadAnimatorGraph("no/such/graph.json");
	CHECK(result.graph == nullptr);
	REQUIRE(result.errors.size() == 1);
	CHECK(result.errors[0].find("no/such/graph.json") != std::string::npos);
}

TEST_CASE("A scene names its animator's graph", "[graphics][animator][scene]")
{
	engine::ecs::TypeRegistry types;
	engine::ecs::RegisterEngineComponents(types);

	engine::ecs::World world;
	world.resources.Emplace<AnimatorGraphs>().Set("hero", ParseAnimatorGraph(Parse(kGraph), Resolve).graph);

	const auto scene = Parse(R"({"format": 1, "entities": [
	    {"id": 1, "components": {"Animator": {"graph": "hero"}, "Sprite": {}}}]})");
	const auto loaded = engine::ecs::LoadScene(world.registry, types, scene);
	REQUIRE(loaded.Ok());
	REQUIRE(loaded.entities.size() == 1);

	engine::ecs::FrameContext context{.dt = 0.1};
	AnimatorSystem(world, context);
	const auto& animator = world.registry.GetComponent<Animator>(loaded.entities[0]);
	CHECK(CurrentStateName(animator) == "idle");
	CHECK(world.registry.GetComponent<Animation>(loaded.entities[0]).clip.frames == 4);

	// Saving writes only the graph name.
	engine::ecs::Issues issues;
	const JsonValue saved = engine::ecs::SaveScene(world.registry, types, issues);
	REQUIRE(issues.Ok());
	const JsonValue* saveEntity = saved.Find("entities");
	REQUIRE(saveEntity != nullptr);
	const JsonValue* saveAnimator = (*saveEntity)[0].Find("components")->Find("Animator");
	REQUIRE(saveAnimator != nullptr);
	CHECK(saveAnimator->Size() == 1);
	CHECK(saveAnimator->Find("graph")->AsString() == "hero");

	// and the saved scene loads again.
	engine::ecs::Registry again;
	const auto reloaded = engine::ecs::LoadScene(again, types, saved);
	REQUIRE(reloaded.Ok());
	CHECK(again.GetComponent<Animator>(reloaded.entities[0]).graphName == "hero");
}

TEST_CASE("toSelf needs a trigger condition", "[graphics][animator]")
{
	const auto result =
	    ParseAnimatorGraph(Parse(R"({"states": [{"name": "a", "clip": {"firstFrame": {"width": 1, "height": 1}}}],
	  "anyState": [{"to": "a", "toSelf": true, "when": [{"parameter": "hp", "op": "less", "value": 1}]}]})"));
	CHECK(result.graph == nullptr);
	CHECK(HasError(result, "anyState[0].toSelf: needs a \"trigger\" condition"));
}

TEST_CASE("A scene entity keeps its Sprite untouched until its graph is found", "[graphics][animator][scene]")
{
	engine::ecs::World world;
	const auto entity = world.registry.Create();
	world.registry.Add<Animator>(entity, Animator{.graphName = "late"});
	world.registry.Add<Sprite>(entity, Sprite{.source = {.x = 5, .y = 6, .width = 7, .height = 8}});
	engine::ecs::FrameContext context{.dt = 0.1};
	AnimatorSystem(world, context);
	CHECK_FALSE(world.registry.HasComponent<Animation>(entity)); // so AnimationSystem leaves the Sprite alone

	world.resources.Emplace<AnimatorGraphs>().Set("late", ParseAnimatorGraph(Parse(kGraph), Resolve).graph);
	AnimatorSystem(world, context);
	CHECK(world.registry.HasComponent<Animation>(entity));
}
