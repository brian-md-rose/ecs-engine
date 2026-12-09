#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "devui/profiler.hpp"
#include "editor/editor.hpp"

namespace engine::ecs
{
	struct World;
}

namespace engine::editor
{
	// The data types live in devui (the editor's Profiler panel and devui's performance widget share them).
	using devui::CountsByPopulation;
	using devui::ProfilerHistory;
	using devui::ProfilerSample;
	using devui::ProfilerSummary;
	using devui::SlowestFirst;
	using devui::Summarize;

	// What the game's Update costs, handed from the editor's Update to the panel's frame.
	class Profiler
	{
		double pendingUpdateMs = 0.0;
		long lastFrame = -2;

	public:
		// Adds time spent in one Update call; the panel takes the total at its next frame.
		void AddUpdateMs(double ms) noexcept { pendingUpdateMs += ms; }

		// The update time gathered since the last frame the panel drew, for frame number `frame` (consecutive frames
		// differ by 1). If the panel skipped frames (it was closed), what piled up meanwhile is dropped and 0 returned.
		[[nodiscard]] double TakeUpdateMs(long frame) noexcept
		{
			const double ms = frame == lastFrame + 1 ? pendingUpdateMs : 0.0;
			pendingUpdateMs = 0.0;
			lastFrame = frame;
			return ms;
		}
	};

	// Adds the Profiler panel: a frame-time graph (the last 240 frames, with the update share), average, worst and
	// FPS, the entity count, a table of each system's time (while a scheduler is given) and a table of how many
	// entities have each component. Frames are only recorded while the panel is open. `world` gives the world to count
	// (the played one when playing). `scheduler` gives the scheduler of the game that is running, or null when none is
	// (the table then asks for Play); leave it empty for a game with no scheduler. Returns the Profiler the caller
	// feeds with Update times (may be ignored: the update share then reads 0).
	std::shared_ptr<Profiler> AddProfilerPanel(Editor& editor, std::function<ecs::World&()> world,
	                                              std::function<const ecs::Scheduler*()> scheduler = {});
} // namespace engine::editor
