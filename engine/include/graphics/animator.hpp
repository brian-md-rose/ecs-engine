#pragma once

// Provisional (see docs/api-stability.md): new after v0.20.
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ecs/entity.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/animation.hpp"

// An animator state graph: states (each a Clip), transitions between them, and named parameters
// that the transitions test. Pure except for AnimatorSystem, so the logic is tested directly.
namespace engine::graphics
{
	enum class AnimatorOp
	{
		Greater,  // parameter > value
		Less,     // parameter < value
		Equal,    // parameter == value
		NotEqual, // parameter != value
		IsTrue,   // parameter != 0
		IsFalse,  // parameter == 0
		Trigger   // parameter != 0, and the parameter is reset to 0 when the transition is taken
	};

	struct AnimatorCondition
	{
		std::string parameter{};
		AnimatorOp op = AnimatorOp::IsTrue;
		float value = 0.0f; // the number compared with, for Greater, Less, Equal and NotEqual
	};

	struct AnimatorTransition
	{
		std::size_t to = 0;                          // index into AnimatorGraph::states
		std::vector<AnimatorCondition> conditions{}; // all must hold; none means always
		bool hasExitTime = false;                    // wait until the state has been shown exitTime seconds
		float exitTime = 0.0f;
		// Only for AnimatorGraph::anyState: allow the transition while already in `to`, which restarts that
		// state's clip (a hit while hurt). Give it a Trigger condition: any other condition stays true, so the
		// state would restart every update. Off, an any-state transition into the current state is skipped.
		bool toSelf = false;
	};

	struct AnimatorState
	{
		std::string name{};
		Clip clip{};
		std::vector<AnimatorTransition> transitions{}; // tried in order; the first that holds is taken
	};

	struct AnimatorGraph
	{
		std::vector<AnimatorState> states{};
		std::size_t entry = 0; // the state a new Animator starts in
		// Transitions that can be taken from any state, tried before the current state's own (so "hurt" and
		// "die" win over "run"). One into the state already shown is skipped unless it has toSelf.
		std::vector<AnimatorTransition> anyState{};
	};

	// Graphs by name, a resource: scene files name their graph and AnimatorSystem looks it up here. Fill it at
	// start-up, from files (LoadAnimatorGraph in graphics/animatorgraphfile.hpp) or code.
	class AnimatorGraphs
	{
		std::map<std::string, std::shared_ptr<const AnimatorGraph>, std::less<>> byName;

	public:
		// Adds or replaces the graph called name.
		void Set(std::string name, std::shared_ptr<const AnimatorGraph> graph)
		{
			byName[std::move(name)] = std::move(graph);
		}
		// nullptr if there is none.
		[[nodiscard]] std::shared_ptr<const AnimatorGraph> Find(std::string_view name) const
		{
			const auto found = byName.find(name);
			return found == byName.end() ? nullptr : found->second;
		}
		[[nodiscard]] std::size_t Count() const noexcept { return byName.size(); }
	};

	// Component: runs a graph. Put it on an entity with Sprite; AnimatorSystem adds the Animation if it is
	// missing, picks the clip, and AnimationSystem draws it. The graph is shared, so many entities can use one.
	// A scene saves only graphName (the "graph" field): while `graph` is empty, AnimatorSystem looks the name up
	// in the AnimatorGraphs resource. Code can set `graph` directly instead.
	struct Animator
	{
		std::shared_ptr<const AnimatorGraph> graph{};
		std::string graphName{};
		std::size_t state = 0;
		float stateTime = 0.0f; // seconds in the current state; not wrapped when the clip loops
		bool started = false;   // false until the first update puts it in graph->entry
		std::map<std::string, float, std::less<>> parameters{};
	};

	// Parameters. A parameter that was never set reads as 0, so a missing one is false.
	void SetFloat(Animator& animator, const std::string& name, float value);
	void SetBool(Animator& animator, const std::string& name, bool value);
	void SetTrigger(Animator& animator, const std::string& name); // stays set until a transition uses it
	[[nodiscard]] float GetParameter(const Animator& animator, const std::string& name) noexcept;

	// The index of the state called name, or -1.
	[[nodiscard]] int FindState(const AnimatorGraph& graph, const std::string& name) noexcept;

	// The name of the state shown, or "" if there is no graph or the state is out of range.
	[[nodiscard]] const std::string& CurrentStateName(const Animator& animator) noexcept;

	// Moves the animator on by seconds: puts it in the entry state if new, adds the time, and takes the
	// first transition that holds: the graph's any-state transitions first, then the current state's own
	// (at most one per call, so a loop of always-true transitions can't spin). The call that puts a new
	// animator in its entry state takes no transition, so the entry state is shown for one update at least.
	// Returns true if a state was entered, which includes a transition to the same state (it restarts the
	// clip). Out-of-range indices are ignored.
	bool StepAnimator(Animator& animator, float seconds);

	// Published when an Animator changes state (the entry state counts), so a game can react, e.g. play a sound.
	struct AnimatorStateChanged
	{
		ecs::Entity entity;
		std::size_t state = 0;
	};

	// Steps every Animator by context.dt and plays its state's clip on the entity's Animation. Schedule it
	// in LateUpdate before AnimationSystem; give it the same run condition, so it freezes while paused.
	void AnimatorSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::graphics
