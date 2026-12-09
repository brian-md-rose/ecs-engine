#include "devui/profiler.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

namespace engine::devui
{
	void ProfilerHistory::Add(const ProfilerSample& sample)
	{
		if (samples.size() < capacity)
		{
			samples.push_back(sample);
			return;
		}
		samples[next] = sample;
		next = (next + 1) % capacity;
	}

	std::vector<ProfilerSample> ProfilerHistory::Ordered() const
	{
		std::vector<ProfilerSample> ordered;
		ordered.reserve(samples.size());
		if (samples.size() < capacity)
		{
			ordered = samples;
			return ordered;
		}
		ordered.insert(ordered.end(), samples.begin() + static_cast<std::ptrdiff_t>(next), samples.end());
		ordered.insert(ordered.end(), samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(next));
		return ordered;
	}

	ProfilerSummary Summarize(const std::vector<ProfilerSample>& samples)
	{
		ProfilerSummary summary;
		if (samples.empty()) return summary;
		double frameTotal = 0.0;
		double updateTotal = 0.0;
		for (const ProfilerSample& sample : samples)
		{
			frameTotal += static_cast<double>(sample.frameMs);
			updateTotal += static_cast<double>(sample.updateMs);
			summary.maxFrameMs = std::max(summary.maxFrameMs, sample.frameMs);
		}
		const double count = static_cast<double>(samples.size());
		summary.averageFrameMs = static_cast<float>(frameTotal / count);
		summary.averageUpdateMs = static_cast<float>(updateTotal / count);
		if (summary.averageFrameMs > 0.0F) summary.fps = 1000.0F / summary.averageFrameMs;
		return summary;
	}

	std::vector<ecs::Registry::ComponentCount> CountsByPopulation(std::vector<ecs::Registry::ComponentCount> counts)
	{
		std::ranges::stable_sort(counts,
		                         [](const ecs::Registry::ComponentCount& a, const ecs::Registry::ComponentCount& b)
		{
			if (a.count != b.count) return a.count > b.count;
			return a.name < b.name;
		});
		return counts;
	}

	std::vector<ecs::Scheduler::SystemTiming> SlowestFirst(std::vector<ecs::Scheduler::SystemTiming> timings)
	{
		std::ranges::stable_sort(timings,
		                         [](const ecs::Scheduler::SystemTiming& a, const ecs::Scheduler::SystemTiming& b)
		{
			return a.averageMs > b.averageMs;
		});
		return timings;
	}
} // namespace engine::devui
