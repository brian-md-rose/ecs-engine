#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "sequence/easing.hpp"

namespace engine::sequence
{
	// A queue of timed steps run one after another: wait, wait until something is true, call a function, tween a
	// value, or run several sequences side by side. Game code appends steps and one system drains them, so a
	// battle's message flow, a cutscene or a screen effect reads top to bottom instead of as a state machine:
	//
	//     sequencer.Call([&] { dialogue.Start(font, "A wild {c:FF8000}Embat{/c} appeared!", options); })
	//         .WaitUntil([&] { return dialogue.Finished(); })
	//         .Tween(1.0f, 0.0f, 0.4f, Ease::OutQuad, [&](float a) { enemy.alpha = a; })
	//         .Wait(0.2f)
	//         .Call([&] { PlayHit(); });
	//
	// Time carries over from step to step, so two one-second steps take two seconds however the updates fall. A
	// step that takes no time (a Call, a Tween of 0 seconds) runs in the same update as the one before it.
	//
	// Pure state, no ECS: a game owns as many as it likes (one per cutscene, one for the battle). With one
	// emplaced as a resource, SequencerSystem updates it. A step is a std::function and may capture anything, so
	// whatever it touches must outlive the sequence; use the entity helpers in sequence/tweens.hpp when a step
	// should survive its entity being destroyed.
	class Sequencer
	{
	public:
		using Action = std::function<void()>;
		using Condition = std::function<bool()>;
		using Setter = std::function<void(float)>;

		Sequencer();
		~Sequencer();
		Sequencer(Sequencer&&) noexcept;
		Sequencer& operator=(Sequencer&&) noexcept;
		Sequencer(const Sequencer&) = delete;
		Sequencer& operator=(const Sequencer&) = delete;

		// Appends a step that takes seconds. Zero or less takes no time.
		Sequencer& Wait(float seconds);

		// Appends a step that holds the sequence until condition returns true. It is asked once per update, and
		// the first time at once, so one that is already true takes no time. Skip() does not wait for it.
		Sequencer& WaitUntil(Condition condition);

		// Appends a step that calls action. It may append more steps (they run after the ones already queued),
		// and may Clear() or Skip() the sequencer, which then takes effect once the call returns.
		Sequencer& Call(Action action);

		// Appends a step that runs setter(value) every update for seconds, the value going from `from` to `to`
		// with ease: setter(from) when the step starts and exactly setter(to) when it ends, never past it (an
		// Ease may overshoot in between). Zero seconds sets `to` at once.
		Sequencer& Tween(float from, float to, float seconds, Ease ease, Setter setter);

		// Appends a step that runs the given sequences side by side and ends when the last one is empty. Each is
		// a Sequencer built by the caller and moved in.
		template <typename... Branches> Sequencer& Together(Branches&&... branches)
		{
			static_assert((std::is_same_v<Branches, Sequencer> && ...),
			              "Together takes Sequencers by rvalue: pass std::move(branch) or a temporary");
			Step step;
			step.kind = Kind::Together;
			(step.branches.push_back(std::make_unique<Sequencer>(std::move(branches))), ...);
			steps.push_back(std::move(step));
			return *this;
		}

		// Moves the sequence on by seconds, running every step that comes due. Returns the time left over once it
		// is empty (all of seconds for an empty one), 0 while it is not. A run of steps that take no time is
		// stopped after a few thousand, with a warning, in case a Call keeps appending itself.
		double Update(double seconds);

		// Finishes everything now: waits end, WaitUntil conditions are not asked, Calls run, Tweens set their end
		// value, side by side sequences are skipped too. For a button that skips a cutscene.
		void Skip();

		// Forgets every step, without running any. Tweens stay wherever they got to.
		void Clear();

		// Nothing left to run.
		[[nodiscard]] bool Empty() const noexcept { return steps.empty(); }
		[[nodiscard]] bool Busy() const noexcept { return !steps.empty(); }
		[[nodiscard]] std::size_t Size() const noexcept { return steps.size(); }

	private:
		enum class Kind : std::uint8_t
		{
			Wait,
			WaitUntil,
			Call,
			Tween,
			Together,
		};

		struct Step
		{
			Kind kind = Kind::Wait;
			float seconds = 0;
			float from = 0;
			float to = 0;
			Ease ease = Ease::Linear;
			double elapsed = 0;
			bool started = false;
			Action action;
			Condition condition;
			Setter setter;
			std::vector<std::unique_ptr<Sequencer>> branches;
		};

		enum class Pending : std::uint8_t
		{
			None,
			Clear,
			Skip,
		};

		// Runs the front step with `left` seconds to spend; true when it finished (left is then what remains).
		bool Advance(Step& step, double& left);
		void Finish(Step& step);
		void ApplyPending();

		std::deque<Step> steps;
		bool running = false; // inside Update or Skip, where steps must not be dropped from under a call
		Pending pending = Pending::None;
	};

	// Resource: the sequencer SequencerSystem updates. Emplace one at setup.
	//
	//     world.resources.Emplace<sequence::Sequencer>();
	//     scheduler.Add(ecs::Phase::Update, "Sequencer", sequence::SequencerSystem);
	void SequencerSystem(ecs::World& world, const ecs::FrameContext& context);
} // namespace engine::sequence
