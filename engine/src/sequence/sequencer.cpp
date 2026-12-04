#include "sequence/sequencer.hpp"

#include <algorithm>
#include <string>

#include "core/log.hpp"

namespace engine::sequence
{
	namespace
	{
		constexpr int kMaxStepsPerUpdate = 10000;
	} // namespace

	Sequencer::Sequencer() = default;
	Sequencer::~Sequencer() = default;
	Sequencer::Sequencer(Sequencer&&) noexcept = default;
	Sequencer& Sequencer::operator=(Sequencer&&) noexcept = default;

	Sequencer& Sequencer::Wait(float seconds)
	{
		Step step;
		step.kind = Kind::Wait;
		step.seconds = seconds;
		steps.push_back(std::move(step));
		return *this;
	}

	Sequencer& Sequencer::WaitUntil(Condition condition)
	{
		Step step;
		step.kind = Kind::WaitUntil;
		step.condition = std::move(condition);
		steps.push_back(std::move(step));
		return *this;
	}

	Sequencer& Sequencer::Call(Action action)
	{
		Step step;
		step.kind = Kind::Call;
		step.action = std::move(action);
		steps.push_back(std::move(step));
		return *this;
	}

	Sequencer& Sequencer::Tween(float from, float to, float seconds, Ease ease, Setter setter)
	{
		Step step;
		step.kind = Kind::Tween;
		step.from = from;
		step.to = to;
		step.seconds = seconds;
		step.ease = ease;
		step.setter = std::move(setter);
		steps.push_back(std::move(step));
		return *this;
	}

	bool Sequencer::Advance(Step& step, double& left)
	{
		switch (step.kind)
		{
		case Kind::Wait:
		{
			step.elapsed += left;
			if (step.elapsed < static_cast<double>(step.seconds))
			{
				left = 0;
				return false;
			}
			left = step.seconds > 0 ? step.elapsed - static_cast<double>(step.seconds) : left;
			return true;
		}
		case Kind::WaitUntil:
			return !step.condition || step.condition();
		case Kind::Call:
			if (step.action) step.action();
			return true;
		case Kind::Tween:
		{
			if (!step.setter) return true;
			if (step.seconds <= 0)
			{
				step.setter(step.to);
				return true;
			}
			if (!step.started)
			{
				step.started = true;
				step.setter(step.from);
			}
			step.elapsed += left;
			if (step.elapsed >= static_cast<double>(step.seconds))
			{
				step.setter(step.to);
				left = step.elapsed - static_cast<double>(step.seconds);
				return true;
			}
			left = 0;
			step.setter(EaseBetween(step.from, step.to,
			                        static_cast<float>(step.elapsed / static_cast<double>(step.seconds)), step.ease));
			return false;
		}
		case Kind::Together:
		{
			double leftOver = left;
			bool allDone = true;
			for (const auto& branch : step.branches)
			{
				const double branchLeft = branch->Update(left);
				if (branch->Empty())
					leftOver = std::min(leftOver, branchLeft);
				else
					allDone = false;
			}
			if (!allDone)
			{
				left = 0;
				return false;
			}
			left = step.branches.empty() ? left : leftOver;
			return true;
		}
		}
		return true;
	}

	void Sequencer::Finish(Step& step)
	{
		switch (step.kind)
		{
		case Kind::Wait:
		case Kind::WaitUntil:
			break;
		case Kind::Call:
			if (step.action) step.action();
			break;
		case Kind::Tween:
			if (step.setter) step.setter(step.to);
			break;
		case Kind::Together:
			for (const auto& branch : step.branches)
				branch->Skip();
			break;
		}
	}

	void Sequencer::ApplyPending()
	{
		const Pending what = pending;
		pending = Pending::None;
		if (what == Pending::Clear)
		{
			steps.clear();
		}
		else if (what == Pending::Skip)
		{
			// Not called from inside a step now, so Skip can run its steps (which may queue more).
			running = false;
			Skip();
			running = true;
		}
	}

	double Sequencer::Update(double seconds)
	{
		if (running) return 0; // an update from inside one of this sequencer's own steps
		running = true;
		double left = std::max(seconds, 0.0);
		int count = 0;
		while (!steps.empty())
		{
			if (++count > kMaxStepsPerUpdate)
			{
				core::LogWarning("a sequence ran more than " + std::to_string(kMaxStepsPerUpdate) +
				                 " steps without waiting; stopping for this update");
				left = 0;
				break;
			}
			// Deque references stay valid while a step appends to the queue, and Clear is held back until it ends.
			const bool finished = Advance(steps.front(), left);
			if (finished) steps.pop_front();
			if (pending != Pending::None) ApplyPending();
			if (!finished) break;
		}
		running = false;
		return steps.empty() ? left : 0.0;
	}

	void Sequencer::Skip()
	{
		if (running)
		{
			pending = Pending::Skip;
			return;
		}
		running = true;
		int count = 0;
		while (!steps.empty())
		{
			if (++count > kMaxStepsPerUpdate)
			{
				core::LogWarning("a sequence ran more than " + std::to_string(kMaxStepsPerUpdate) +
				                 " steps while skipping; dropping the rest");
				steps.clear();
				break;
			}
			Step step = std::move(steps.front());
			steps.pop_front();
			Finish(step);
			if (pending == Pending::Clear)
			{
				pending = Pending::None;
				steps.clear();
			}
			else if (pending == Pending::Skip)
			{
				pending = Pending::None; // already skipping
			}
		}
		running = false;
	}

	void Sequencer::Clear()
	{
		if (running)
			pending = Pending::Clear;
		else
			steps.clear();
	}

	void SequencerSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		if (Sequencer* sequencer = world.resources.TryGet<Sequencer>()) (void)sequencer->Update(context.dt);
	}
} // namespace engine::sequence
