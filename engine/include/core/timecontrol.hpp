#pragma once

#include <cstdint>
#include <optional>

#include "core/fixedtimestep.hpp"

// How a game reaches the fixed timestep Application owns: a time scale (slow motion, fast forward) and pause. The
// game keeps a TimeRequest and TimeInfo and hands them out through Game::Time(); see docs/time-control.md.
namespace engine::core
{
	// Resource: a game sets what it wants changed. Application applies it before the next frame's updates and
	// clears it. An unset field leaves that setting as it is.
	struct TimeRequest
	{
		std::optional<double> timeScale; // 1 is normal; below 0 is treated as 0, and 0 stops updates without setting paused
		std::optional<bool> paused;      // while paused no update runs and the picture stays where it was
	};

	// Resource, written by Application after each frame's updates: the settings in force and how the frame went.
	struct TimeInfo
	{
		double timeScale = 1.0;
		bool paused = false;
		int updatesThisFrame = 0;         // fixed updates the last frame ran (0 while paused)
		std::uint64_t updatesTotal = 0;   // fixed updates run since Run began
		std::uint64_t framesTotal = 0;    // frames drawn since Run began
		std::uint64_t stallCapHits = 0;   // frames where the max-updates cap dropped time (FixedTimestep::MaxUpdates)
		// The last finished frame, in seconds, all from the same frame: game updates (all of its fixed updates), drawing
		// (the game's Render and the editor, not the swap in Present), and its whole length from start to end, which
		// includes the swap and any VSync or frame-cap wait. Zero until one frame has finished.
		double lastUpdateSeconds = 0.0;
		double lastRenderSeconds = 0.0;
		double lastFrameSeconds = 0.0;
	};

	// Application's plumbing (Internal, docs/api-stability.md). The old names in engine::core forward for one release.
	namespace detail
	{
		// Applies and clears a pending request. Does nothing for an unset field.
		inline void ApplyTimeRequest(FixedTimestep& timestep, TimeRequest& request)
		{
			if (request.timeScale) timestep.SetTimeScale(*request.timeScale > 0.0 ? *request.timeScale : 0.0); // below 0, and NaN, count as 0
			if (request.paused) timestep.SetPaused(*request.paused);
			request = {};
		}

		// Copies the settings in force into the info (the counters are Application's to keep).
		inline void FillTimeInfo(const FixedTimestep& timestep, TimeInfo& info)
		{
			info.timeScale = timestep.TimeScale();
			info.paused = timestep.Paused();
		}
	} // namespace detail
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline void ApplyTimeRequest(FixedTimestep& timestep, TimeRequest& request)
	{
		detail::ApplyTimeRequest(timestep, request);
	}
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline void FillTimeInfo(const FixedTimestep& timestep, TimeInfo& info)
	{
		detail::FillTimeInfo(timestep, info);
	}
} // namespace engine::core
