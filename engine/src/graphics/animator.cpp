#include "graphics/animator.hpp"

namespace engine::graphics
{
	namespace
	{
		const std::string kNoName;

		bool Holds(const AnimatorCondition& condition, float value) noexcept
		{
			switch (condition.op)
			{
			case AnimatorOp::Greater: return value > condition.value;
			case AnimatorOp::Less: return value < condition.value;
			case AnimatorOp::Equal: return value == condition.value;
			case AnimatorOp::NotEqual: return value != condition.value;
			case AnimatorOp::IsTrue:
			case AnimatorOp::Trigger: return value != 0.0f;
			case AnimatorOp::IsFalse: return value == 0.0f;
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

	void SetFloat(Animator& animator, const std::string& name, float value) { animator.parameters[name] = value; }

	void SetBool(Animator& animator, const std::string& name, bool value)
	{
		animator.parameters[name] = value ? 1.0f : 0.0f;
	}

	void SetTrigger(Animator& animator, const std::string& name) { animator.parameters[name] = 1.0f; }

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

		bool changed = false;
		if (!animator.started)
		{
			animator.started = true;
			animator.state = graph.entry < graph.states.size() ? graph.entry : 0;
			animator.stateTime = 0.0f;
			changed = true;
		}
		else
		{
			if (animator.state >= graph.states.size()) return false;
			if (seconds > 0.0f) animator.stateTime += seconds;
		}

		for (const AnimatorTransition& transition : graph.states[animator.state].transitions)
		{
			if (transition.to >= graph.states.size() || !CanTake(animator, transition)) continue;
			for (const AnimatorCondition& condition : transition.conditions)
				if (condition.op == AnimatorOp::Trigger) animator.parameters[condition.parameter] = 0.0f;
			animator.state = transition.to;
			animator.stateTime = 0.0f;
			changed = true;
			break;
		}
		return changed;
	}

	void AnimatorSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		const auto dt = static_cast<float>(context.dt);
		world.registry.Each<Animator, Animation>(
		    [&events = world.events, dt](ecs::Entity entity, Animator& animator, Animation& animation)
		{
			const bool changed = StepAnimator(animator, dt);
			if (animator.graph && animator.state < animator.graph->states.size())
				animation = Play(animation, animator.graph->states[animator.state].clip);
			if (changed) events.Publish(AnimatorStateChanged{.entity = entity, .state = animator.state});
		});
	}
} // namespace engine::graphics
