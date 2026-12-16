#include <catch2/catch_test_macros.hpp>

#include <limits>

#include "core/fixedtimestep.hpp"
#include "core/timecontrol.hpp"

namespace
{
	namespace detail = engine::core::detail;
	using engine::core::FixedTimestep;
	using engine::core::TimeInfo;
	using engine::core::TimeRequest;

	constexpr double kStep = 1.0 / 60.0;
} // namespace

TEST_CASE("An empty time request changes nothing", "[timecontrol]")
{
	FixedTimestep timestep(kStep);
	timestep.SetTimeScale(2.0);
	TimeRequest request;
	detail::ApplyTimeRequest(timestep, request);
	CHECK(timestep.TimeScale() == 2.0);
	CHECK_FALSE(timestep.Paused());
}

TEST_CASE("A time request sets the scale and pause, then clears", "[timecontrol]")
{
	FixedTimestep timestep(kStep);
	TimeRequest request{.timeScale = 4.0, .paused = true};
	detail::ApplyTimeRequest(timestep, request);
	CHECK(timestep.TimeScale() == 4.0);
	CHECK(timestep.Paused());
	CHECK_FALSE(request.timeScale.has_value());
	CHECK_FALSE(request.paused.has_value());
	CHECK(timestep.Advance(kStep * 3) == 0); // paused

	request.paused = false;
	detail::ApplyTimeRequest(timestep, request);
	CHECK(timestep.TimeScale() == 4.0); // the scale was left alone
	CHECK(timestep.Advance(kStep) == 4);
}

TEST_CASE("Time info reports the settings in force", "[timecontrol]")
{
	FixedTimestep timestep(kStep);
	timestep.SetTimeScale(0.5);
	timestep.SetPaused(true);
	TimeInfo info;
	detail::FillTimeInfo(timestep, info);
	CHECK(info.timeScale == 0.5);
	CHECK(info.paused);
}

TEST_CASE("A negative time scale is treated as zero, and zero is not a pause", "[timecontrol]")
{
	FixedTimestep timestep(kStep);
	TimeRequest request;
	request.timeScale = -3.0;
	detail::ApplyTimeRequest(timestep, request);
	CHECK(timestep.TimeScale() == 0.0);
	CHECK_FALSE(timestep.Paused());
	CHECK(timestep.Advance(kStep * 5) == 0);
}

TEST_CASE("A time scale that is not a number is treated as zero", "[timecontrol]")
{
	FixedTimestep timestep(kStep);
	TimeRequest request;
	request.timeScale = std::numeric_limits<double>::quiet_NaN();
	detail::ApplyTimeRequest(timestep, request);
	CHECK(timestep.TimeScale() == 0.0);
	CHECK(timestep.Advance(kStep * 5) == 0);
}
