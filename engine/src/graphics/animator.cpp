#include "graphics/animator.hpp"

#include <vector>

namespace engine::graphics
{
	namespace
	{
		const std::string kNoName;

		bool Holds(const AnimatorCondition& condition, float value) noexcept
		{
			switch (condition.op)
			{
			case AnimatorOp::Greater:
				return value > condition.value;
			case AnimatorOp::Less:
				return value < condition.value;
			case AnimatorOp::Equal:
				return value == condition.value;
			case AnimatorOp::NotEqual:
				return value != condition.value;
			case AnimatorOp::IsTrue:
			case AnimatorOp::Trigger:
				return value != 0.0f;
			case AnimatorOp::IsFalse:
				return value == 0.0f;
			}
			return false;
		}

		bool CanTake(const Animator& animator, const AnimatorTransition& transition)
		{
			if (transition.hasExitTime && animator.stateTime < transition.exitTime) return false;
			for (const AnimatorCondition& condition : transition.conditions)
				if (!Holds(condition, GetParameter(animator, condition.parameter))) return false;
			return true;
		}
	} // namespace

	void SetFloat(Animator& animator, const std::string& name, float value)
	{
		animator.parameters[name] = value;
	}

	void SetBool(Animator& animator, const std::string& name, bool value)
	{
		animator.parameters[name] = value ? 1.0f : 0.0f;
	}

	void SetTrigger(Animator& animator, const std::string& name)
	{
		animator.parameters[name] = 1.0f;
	}

	float GetParameter(const Animator& animator, const std::string& name) noexcept
	{
		const auto found = animator.parameters.find(name);
		return found == animator.parameters.end() ? 0.0f : found->second;
	}

	int FindState(const AnimatorGraph& graph, const std::string& name) noexcept
	{
		for (std::size_t i = 0; i < graph.states.size(); ++i)
			if (graph.states[i].name == name) return static_cast<int>(i);
		return -1;
	}

	const std::string& CurrentStateName(const Animator& animator) noexcept
	{
		if (!animator.graph || animator.state >= animator.graph->states.size()) return kNoName;
		return animator.graph->states[animator.state].name;
	}

	bool StepAnimator(Animator& animator, float seconds)
	{
		if (!animator.graph || animator.graph->states.empty()) return false;
		const AnimatorGraph& graph = *animator.graph;

		if (!animator.started)
		{
			animator.started = true;
			animator.state = graph.entry < graph.states.size() ? graph.entry : 0;
			animator.stateTime = 0.0f;
			return true;
		}
		if (animator.state >= graph.states.size()) return false;
		if (seconds > 0.0f) animator.stateTime += seconds;

		const auto take = [&animator](const AnimatorTransition& transition)
		{
			for (const AnimatorCondition& condition : transition.conditions)
				if (condition.op == AnimatorOp::Trigger) animator.parameters[condition.parameter] = 0.0f;
			animator.state = transition.to;
			animator.stateTime = 0.0f;
		};
		for (const AnimatorTransition& transition : graph.anyState)
		{
			if (transition.to >= graph.states.size() || (transition.to == animator.state && !transition.toSelf))
				continue;
			if (!CanTake(animator, transition)) continue;
			take(transition);
			return true;
		}
		for (const AnimatorTransition& transition : graph.states[animator.state].transitions)
		{
			if (transition.to >= graph.states.size() || !CanTake(animator, transition)) continue;
			take(transition);
			return true;
		}
		return false;
	}

	void AnimatorSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		const auto dt = static_cast<float>(context.dt);
		const AnimatorGraphs* graphs = world.resources.TryGet<AnimatorGraphs>();

		// A scene gives only an Animator: add the Animation it drives. Collected first, since Each forbids adding.
		std::vector<ecs::Entity> needAnimation;
		world.registry.Each<Animator>(ecs::Without<Animation>,
		                              [&needAnimation, graphs](ecs::Entity entity, Animator& animator)
		{
			if (!animator.graph && graphs != nullptr && !animator.graphName.empty())
				animator.graph = graphs->Find(animator.graphName);
			// Not before the graph is found: an Animation with no clip would blank the Sprite's source.
			if (animator.graph) needAnimation.push_back(entity);
		});
		for (const ecs::Entity entity : needAnimation)
			world.registry.Add<Animation>(entity);

		world.registry.Each<Animator, Animation>(
		    [&events = world.events, graphs, dt](ecs::Entity entity, Animator& animator, Animation& animation)
		{
			if (!animator.graph && graphs != nullptr && !animator.graphName.empty())
				animator.graph = graphs->Find(animator.graphName);
			const bool changed = StepAnimator(animator, dt);
			if (animator.graph && animator.state < animator.graph->states.size())
			{
				const Clip& clip = animator.graph->states[animator.state].clip;
				// Entering a state starts its clip over, even when it is the clip already playing.
				animation = changed ? Animation{.clip = clip, .elapsed = 0.0f} : Play(animation, clip);
			}
			if (changed) events.Publish(AnimatorStateChanged{.entity = entity, .state = animator.state});
		});
	}
} // namespace engine::graphics
