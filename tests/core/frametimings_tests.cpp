#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <string>

#include "core/frametimings.hpp"

using Catch::Approx;
using namespace engine::core;

TEST_CASE("Timings keep the average and the worst of a run", "[core][frametimings]")
{
	FrameTimings timings;
	CHECK(timings.Summary().frames == 0);
	CHECK(timings.Summary().fps == 0.0);
	timings.AddFrame(0.001, 0.002, 0.010, 1);
	timings.AddFrame(0.003, 0.004, 0.030, 2);
	const FrameTimingSummary s = timings.Summary();
	CHECK(s.frames == 2);
	CHECK(s.updates == 3);
	CHECK(s.updateAverageMs == Approx(2.0));
	CHECK(s.updateWorstMs == Approx(3.0));
	CHECK(s.renderAverageMs == Approx(3.0));
	CHECK(s.renderWorstMs == Approx(4.0));
	CHECK(s.frameAverageMs == Approx(20.0));
	CHECK(s.frameWorstMs == Approx(30.0));
	CHECK(s.fps == Approx(50.0));
	timings.Reset();
	CHECK(timings.Frames() == 0);
}

TEST_CASE("Bad times count as zero", "[core][frametimings]")
{
	FrameTimings timings;
	timings.AddFrame(-1.0, std::nan(""), std::numeric_limits<double>::infinity(), -3);
	const FrameTimingSummary s = timings.Summary();
	CHECK(s.frames == 1);
	CHECK(s.updates == 0);
	CHECK(s.frameWorstMs == 0.0);
	CHECK(s.fps == 0.0);
}

TEST_CASE("The summary and CSV text have a fixed shape", "[core][frametimings]")
{
	FrameTimings timings;
	timings.AddFrame(0.001, 0.002, 0.016, 1);
	CHECK(detail::FormatSummary(timings.Summary()) ==
	      "frames=1 updates=1 fps=62.5 update_ms=1.000/1.000 render_ms=2.000/2.000 frame_ms=16.000/16.000");
	CHECK(detail::FrameCsvHeader() == "frame,update_ms,render_ms,frame_ms,updates\n");
	CHECK(detail::FrameCsvRow(7, 0.001, 0.002, 0.016, 2) == "7,1.0000,2.0000,16.0000,2\n");
}

TEST_CASE("Bench options are read in both forms", "[core][frametimings]")
{
	const char* argv[] = {"game", "--bench-frames", "600", "--frame-csv=soak.csv", "--other"};
	const BenchArgs args = ParseBenchArgs(5, argv);
	CHECK(args.error.empty());
	CHECK(args.frames == 600);
	CHECK(args.csvPath == "soak.csv");
	CHECK(BenchArgWidth("--bench-frames") == 2);
	CHECK(BenchArgWidth("--bench-frames=5") == 1);
	CHECK(BenchArgWidth("--frame-csv") == 2);
	CHECK(BenchArgWidth("--bench-framesx") == 0);
	CHECK(BenchArgWidth("--other") == 0);
}

TEST_CASE("Bad bench options are reported and left off", "[core][frametimings]")
{
	{
		const char* argv[] = {"game", "--bench-frames=abc"};
		const BenchArgs args = ParseBenchArgs(2, argv);
		CHECK_FALSE(args.error.empty());
		CHECK(args.frames == 0);
	}
	{
		const char* argv[] = {"game", "--bench-frames", "0"};
		CHECK_FALSE(ParseBenchArgs(3, argv).error.empty());
	}
	{
		const char* argv[] = {"game", "--frame-csv"};
		const BenchArgs args = ParseBenchArgs(2, argv);
		CHECK_FALSE(args.error.empty());
		CHECK(args.csvPath.empty());
	}
}

TEST_CASE("Odd bench option values are errors, and a later good option still applies", "[core][frametimings]")
{
	{
		const char* argv[] = {"game", "--bench-frames="};
		CHECK_FALSE(ParseBenchArgs(2, argv).error.empty());
	}
	{
		const char* argv[] = {"game", "--frame-csv="};
		const BenchArgs args = ParseBenchArgs(2, argv);
		CHECK_FALSE(args.error.empty());
		CHECK(args.csvPath.empty());
	}
	{
		const char* argv[] = {"game", "--bench-frames", "99999999999999999999"};
		const BenchArgs args = ParseBenchArgs(3, argv);
		CHECK_FALSE(args.error.empty());
		CHECK(args.frames == 0);
	}
	{
		const char* argv[] = {"game", "--bench-frames", "--frame-csv", "x.csv"};
		const BenchArgs args = ParseBenchArgs(4, argv); // the flag is taken as the value, which is not a number
		CHECK_FALSE(args.error.empty());
		CHECK(args.frames == 0);
	}
	{
		const char* argv[] = {"game", "--bench-frames=oops", "--frame-csv=ok.csv"};
		const BenchArgs args = ParseBenchArgs(3, argv);
		CHECK_FALSE(args.error.empty());
		CHECK(args.csvPath == "ok.csv"); // the good option is kept
	}
}
