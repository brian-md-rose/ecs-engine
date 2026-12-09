#pragma once

#include <cstddef>
#include <vector>

#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"

// The data behind a performance readout: frame history, summaries and the sorted system and component tables.
// Plain data with no ImGui, shared by devui::PerfWidget and the editor's Profiler panel, and tested without a window.
namespace engine::devui
{
	// One frame as the Profiler sees it.
	struct ProfilerSample
	{
		float frameMs = 0.0F;  // the whole frame, from the previous one
		float updateMs = 0.0F; // of that, the game's Update (0 while nothing runs)
		std::size_t entities = 0;
	};

	// The last `capacity` frames, oldest first. Plain data, so it is tested without a window.
	class ProfilerHistory
	{
		std::vector<ProfilerSample> samples; // a ring: `next` is the oldest once full
		std::size_t next = 0;
		std::size_t capacity;

	public:
		explicit ProfilerHistory(std::size_t frames = 240) : capacity(frames == 0 ? 1 : frames) {}

		void Add(const ProfilerSample& sample);
		void Clear() noexcept
		{
			samples.clear();
			next = 0;
		}
		[[nodiscard]] std::size_t Size() const noexcept { return samples.size(); }
		[[nodiscard]] std::size_t Capacity() const noexcept { return capacity; }

		// The samples, oldest first.
		[[nodiscard]] std::vector<ProfilerSample> Ordered() const;
	};

	// Numbers over a run of frames.
	struct ProfilerSummary
	{
		float averageFrameMs = 0.0F;
		float maxFrameMs = 0.0F;
		float averageUpdateMs = 0.0F;
		float fps = 0.0F; // from the average frame time; 0 without frames
	};
	[[nodiscard]] ProfilerSummary Summarize(const std::vector<ProfilerSample>& samples);

	// The component counts, biggest first (ties by name).
	[[nodiscard]] std::vector<ecs::Registry::ComponentCount> CountsByPopulation(
	    std::vector<ecs::Registry::ComponentCount> counts);

	// The systems slowest first (by smoothed time; ties keep run order).
	[[nodiscard]] std::vector<ecs::Scheduler::SystemTiming> SlowestFirst(
	    std::vector<ecs::Scheduler::SystemTiming> timings);
} // namespace engine::devui
