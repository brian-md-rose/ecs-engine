#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// How long frames take, over a whole run: the average and the worst of the time spent in game updates, in drawing, and
// between one frame and the next. FrameStats shows the last second; this keeps the run, so a spike in minute twenty is
// still there at the end, and prints one summary line for scripts and soak tests (`--bench-frames N`).
namespace engine::core
{
	struct FrameTimingSummary
	{
		std::uint64_t frames = 0;
		std::uint64_t updates = 0; // fixed updates run
		double seconds = 0.0;      // total frame time
		double updateAverageMs = 0.0;
		double updateWorstMs = 0.0;
		double renderAverageMs = 0.0;
		double renderWorstMs = 0.0;
		double frameAverageMs = 0.0;
		double frameWorstMs = 0.0;
		double fps = 0.0;
	};

	class FrameTimings
	{
		std::uint64_t frames = 0;
		std::uint64_t updates = 0;
		double frameTotal = 0.0;
		double updateTotal = 0.0;
		double renderTotal = 0.0;
		double updateWorst = 0.0;
		double renderWorst = 0.0;
		double frameWorst = 0.0;

	public:
		// Counts one frame. All times are in seconds: `update` is the time in game updates (all of the frame's fixed
		// updates together), `render` the time drawing, `frame` the whole frame from start to end, swap and wait included
		// (the number a player feels), and `updatesRun` the fixed updates this frame ran. Negative and NaN times count
		// as 0.
		void AddFrame(double update, double render, double frame, int updatesRun) noexcept;

		[[nodiscard]] FrameTimingSummary Summary() const noexcept;
		[[nodiscard]] std::uint64_t Frames() const noexcept { return frames; }
		void Reset() noexcept { *this = FrameTimings{}; }
	};

	// Output formats for --bench-frames and --frame-csv (Internal, docs/api-stability.md). The old names in
	// engine::core forward for one release.
	namespace detail
	{
		// One line: "frames=1200 updates=1200 fps=143.2 update_ms=avg/worst render_ms=avg/worst frame_ms=avg/worst".
		[[nodiscard]] std::string FormatSummary(const FrameTimingSummary& summary);

		// A CSV file of one row per frame, for plotting a soak run: a header, then frame, update, render and frame
		// milliseconds and the fixed updates run.
		[[nodiscard]] std::string FrameCsvHeader();
		[[nodiscard]] std::string FrameCsvRow(std::uint64_t frame, double update, double render, double frameTime,
		                                      int updatesRun);
	} // namespace detail
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline std::string FormatSummary(const FrameTimingSummary& summary)
	{
		return detail::FormatSummary(summary);
	}
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline std::string FrameCsvHeader()
	{
		return detail::FrameCsvHeader();
	}
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline std::string FrameCsvRow(std::uint64_t frame, double update, double render, double frameTime, int updatesRun)
	{
		return detail::FrameCsvRow(frame, update, render, frameTime, updatesRun);
	}

	// The command-line options for a timing run: `--bench-frames N` (run N frames, print the summary line, then exit)
	// and `--frame-csv PATH` (write one CSV row per frame). Either may be written --name=value.
	struct BenchArgs
	{
		int frames = 0;                 // 0: off
		std::filesystem::path csvPath;  // empty: no file
		std::string error;              // what was wrong with an option, empty if nothing
	};

	// How many entries of the command line arg takes up if it is one of the options above: 2 for the form with a
	// separate value, 1 for --name=value, 0 for anything else.
	[[nodiscard]] int BenchArgWidth(std::string_view arg) noexcept;

	// Reads the options out of argv[1..argc). Other arguments are ignored. A bad value is reported in `error`.
	[[nodiscard]] BenchArgs ParseBenchArgs(int argc, const char* const* argv);
} // namespace engine::core
