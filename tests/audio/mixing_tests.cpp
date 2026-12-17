#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "audio/mixing.hpp"

namespace
{
	using Catch::Matchers::WithinAbs;
	using engine::audio::ChooseVoice;
	using engine::audio::DuckSettings;
	using engine::audio::StepDuck;
	using engine::audio::VoiceState;
} // namespace

TEST_CASE("A free voice is taken first", "[audio][mixing]")
{
	const std::array<VoiceState, 3> voices{{{.busy = true, .priority = 0, .serial = 1},
	                                        {.busy = false, .priority = 0, .serial = 0},
	                                        {.busy = true, .priority = 0, .serial = 2}}};
	CHECK(ChooseVoice(voices, 0) == 1);
	CHECK(ChooseVoice(voices, -5) == 1); // even a lowest-priority sound
}

TEST_CASE("With every voice busy the oldest of the lowest priority is replaced", "[audio][mixing]")
{
	const std::array<VoiceState, 4> voices{{{.busy = true, .priority = 5, .serial = 1},
	                                        {.busy = true, .priority = 1, .serial = 7},
	                                        {.busy = true, .priority = 1, .serial = 3},
	                                        {.busy = true, .priority = 2, .serial = 2}}};
	CHECK(ChooseVoice(voices, 1) == 2); // priority 1, and 3 is older than 7
	CHECK(ChooseVoice(voices, 9) == 2);
}

TEST_CASE("A sound that is less important than everything playing is dropped", "[audio][mixing]")
{
	const std::array<VoiceState, 2> voices{
	    {{.busy = true, .priority = 3, .serial = 1}, {.busy = true, .priority = 4, .serial = 2}}};
	CHECK(ChooseVoice(voices, 2) == voices.size());
	CHECK(ChooseVoice(voices, 3) == 0); // equal priority may replace the older
	CHECK(ChooseVoice({}, 0) == 0);     // no voices at all: nothing to choose, so "none"
}

TEST_CASE("Volumes are clamped and multiplied", "[audio][mixing]")
{
	using namespace engine::audio;
	CHECK(detail::ClampVolume(-1.0f) == 0.0f);
	CHECK(detail::ClampVolume(2.0f) == 1.0f);
	CHECK(detail::ClampVolume(std::numeric_limits<float>::quiet_NaN()) == 0.0f);
	CHECK(detail::ClampVolume(0.25f) == 0.25f);
	CHECK_THAT(VoiceGain(0.5f, 0.5f, 1.0f), WithinAbs(0.25, 1e-6));
	CHECK_THAT(VoiceGain(0.5f, 0.5f, 0.5f), WithinAbs(0.125, 1e-6));
	CHECK(VoiceGain(1.0f, 0.0f, 1.0f) == 0.0f); // a muted bus silences the voice
	CHECK(VoiceGain(5.0f, 5.0f, 5.0f) == 1.0f); // never louder than the file
}

TEST_CASE("Pitch varies around 1 within the variance", "[audio][mixing]")
{
	using namespace engine::audio;
	CHECK(detail::PitchRatio(0.0f, 0.0f) == 1.0f);
	CHECK(detail::PitchRatio(0.0f, 1.0f) == 1.0f);
	CHECK_THAT(detail::PitchRatio(0.1f, 0.5f), WithinAbs(1.0, 1e-6));
	CHECK_THAT(detail::PitchRatio(0.1f, 0.0f), WithinAbs(0.9, 1e-6));
	CHECK_THAT(detail::PitchRatio(0.1f, 1.0f), WithinAbs(1.1, 1e-6));
	// Silly inputs stay in a sane range.
	CHECK(detail::PitchRatio(50.0f, 0.0f) > 0.0f);
	CHECK(detail::PitchRatio(-1.0f, 0.3f) == 1.0f);
	CHECK(detail::PitchRatio(std::numeric_limits<float>::quiet_NaN(), 0.3f) == 1.0f);
}

TEST_CASE("A crossfade keeps the loudness level and is smooth at the ends", "[audio][mixing]")
{
	using namespace engine::audio;
	CHECK_THAT(detail::Crossfade(0.0f).out, WithinAbs(1.0, 1e-6));
	CHECK_THAT(detail::Crossfade(0.0f).in, WithinAbs(0.0, 1e-6));
	CHECK_THAT(detail::Crossfade(1.0f).out, WithinAbs(0.0, 1e-6));
	CHECK_THAT(detail::Crossfade(1.0f).in, WithinAbs(1.0, 1e-6));
	for (int i = 0; i <= 20; ++i)
	{
		const detail::CrossfadeGains g = detail::Crossfade(static_cast<float>(i) / 20.0f);
		CHECK_THAT(g.out * g.out + g.in * g.in, WithinAbs(1.0, 1e-5));
	}
	// Out only falls and in only rises.
	float previousOut = 2.0f;
	float previousIn = -1.0f;
	for (int i = 0; i <= 20; ++i)
	{
		const detail::CrossfadeGains g = detail::Crossfade(static_cast<float>(i) / 20.0f);
		CHECK(g.out <= previousOut);
		CHECK(g.in >= previousIn);
		previousOut = g.out;
		previousIn = g.in;
	}
	CHECK(detail::Crossfade(-3.0f).out == 1.0f);
	CHECK(detail::Crossfade(9.0f).in == 1.0f);
}

TEST_CASE("A fade moves in a straight line and then stays", "[audio][mixing]")
{
	using namespace engine::audio;
	CHECK(detail::FadeGain(1.0f, 0.0f, 0, 100) == 1.0f);
	CHECK_THAT(detail::FadeGain(1.0f, 0.0f, 25, 100), WithinAbs(0.75, 1e-6));
	CHECK(detail::FadeGain(1.0f, 0.0f, 100, 100) == 0.0f);
	CHECK(detail::FadeGain(1.0f, 0.0f, 500, 100) == 0.0f);
	CHECK(detail::FadeGain(0.2f, 0.8f, 7, 0) == 0.8f); // no time: already there
}

TEST_CASE("An equal-power fade starts and ends exactly and only moves one way", "[audio][mixing]")
{
	using namespace engine::audio;
	CHECK(EqualPowerFade(0.0f, 1.0f, 0, 100) == 0.0f);
	CHECK(EqualPowerFade(0.0f, 1.0f, 100, 100) == 1.0f);
	CHECK(EqualPowerFade(1.0f, 0.0f, 0, 100) == 1.0f);
	CHECK(EqualPowerFade(1.0f, 0.0f, 100, 100) == 0.0f);
	float up = -1.0f;
	float down = 2.0f;
	for (std::uint64_t i = 0; i <= 100; ++i)
	{
		const float rising = EqualPowerFade(0.0f, 1.0f, i, 100);
		const float falling = EqualPowerFade(1.0f, 0.0f, i, 100);
		CHECK(rising >= up);
		CHECK(falling <= down);
		// Over the same time the two stay level in power.
		CHECK_THAT(rising * rising + falling * falling, WithinAbs(1.0, 1e-4));
		up = rising;
		down = falling;
	}
	// From a part-way level.
	CHECK_THAT(EqualPowerFade(0.4f, 0.0f, 0, 10), WithinAbs(0.4, 1e-6));
	CHECK(EqualPowerFade(0.4f, 0.0f, 10, 10) == 0.0f);
}

TEST_CASE("A voice that could not be made is never chosen", "[audio][mixing]")
{
	const std::array<VoiceState, 3> voices{{{.usable = false, .busy = false, .priority = 0, .serial = 0},
	                                        {.busy = true, .priority = 4, .serial = 1},
	                                        {.usable = false, .busy = true, .priority = 0, .serial = 2}}};
	CHECK(ChooseVoice(voices, 9) == 1); // the one usable voice, though it is busy and the others look idle or old
	CHECK(ChooseVoice(voices, 2) == voices.size());

	const std::array<VoiceState, 2> none{{{.usable = false}, {.usable = false}}};
	CHECK(ChooseVoice(none, 9) == none.size());
}

TEST_CASE("Ducking falls to its level while a jingle plays and comes back after, never overshooting", "[audio][mixing]")
{
	const DuckSettings settings{.level = 0.2f, .attackSeconds = 0.1f, .releaseSeconds = 0.5f};

	// Attack: the whole range (1 to 0.2) takes 0.1 s.
	CHECK_THAT(StepDuck(1.0f, true, settings, 0.05f), WithinAbs(0.6, 1e-5));
	CHECK_THAT(StepDuck(0.6f, true, settings, 0.05f), WithinAbs(0.2, 1e-5));
	CHECK(StepDuck(0.25f, true, settings, 5.0f) == 0.2f); // never below the level
	CHECK(StepDuck(0.2f, true, settings, 0.1f) == 0.2f);

	// Release: back up over 0.5 s.
	CHECK_THAT(StepDuck(0.2f, false, settings, 0.25f), WithinAbs(0.6, 1e-5));
	CHECK(StepDuck(0.9f, false, settings, 5.0f) == 1.0f); // never above 1
	CHECK(StepDuck(1.0f, false, settings, 0.1f) == 1.0f);

	// No time, NaN or negative time: nothing moves.
	CHECK(StepDuck(0.7f, true, settings, 0.0f) == 0.7f);
	CHECK(StepDuck(0.7f, true, settings, -1.0f) == 0.7f);
	CHECK(StepDuck(0.7f, false, settings, std::nanf("")) == 0.7f);
}

TEST_CASE("A fade time of zero is instant, and a bad level or current value is made safe", "[audio][mixing]")
{
	CHECK(StepDuck(1.0f, true, {.level = 0.3f, .attackSeconds = 0.0f, .releaseSeconds = 1.0f}, 0.001f) == 0.3f);
	CHECK(StepDuck(0.3f, false, {.level = 0.3f, .attackSeconds = 1.0f, .releaseSeconds = -1.0f}, 0.001f) == 1.0f);
	// A level outside 0 to 1 is clamped, and a current value outside the range is pulled into it.
	CHECK(StepDuck(1.0f, true, {.level = -4.0f, .attackSeconds = 0.0f}, 0.1f) == 0.0f);
	CHECK(StepDuck(std::nanf(""), true, {.level = 0.5f, .attackSeconds = 1.0f}, 0.1f) <= 1.0f);
	CHECK(StepDuck(9.0f, false, {}, 1.0f) == 1.0f);
}

TEST_CASE("Play counters tell played, stolen and dropped apart", "[audio][mixing]")
{
	using engine::audio::PlayCounters;
	const std::array<VoiceState, 2> free{{{.busy = true, .priority = 0, .serial = 1}, {.busy = false, .serial = 0}}};
	const std::array<VoiceState, 2> full{
	    {{.busy = true, .priority = 0, .serial = 1}, {.busy = true, .priority = 0, .serial = 2}}};
	const std::array<VoiceState, 2> important{
	    {{.busy = true, .priority = 9, .serial = 1}, {.busy = true, .priority = 9, .serial = 2}}};
	PlayCounters counters;
	counters.Record(free, ChooseVoice(free, 0));
	CHECK(counters.played == 1);
	CHECK(counters.stolen == 0);
	counters.Record(full, ChooseVoice(full, 0));
	CHECK(counters.played == 2);
	CHECK(counters.stolen == 1);
	counters.Record(important, ChooseVoice(important, 0));
	CHECK(counters.played == 2);
	CHECK(counters.dropped == 1);
}

TEST_CASE("The instance limit allows a sound while fewer than the maximum are playing", "[audio][mixing][limit]")
{
	using engine::audio::UnderInstanceLimit;
	CHECK(UnderInstanceLimit(100, 0)); // no limit
	CHECK(UnderInstanceLimit(100, -1));
	CHECK(UnderInstanceLimit(0, 1));
	CHECK_FALSE(UnderInstanceLimit(1, 1));
	CHECK(UnderInstanceLimit(2, 3));
	CHECK_FALSE(UnderInstanceLimit(3, 3));
}

TEST_CASE("A cooldown holds a sound back until it has passed, per sound", "[audio][mixing][limit]")
{
	using engine::audio::CooldownTracker;
	CooldownTracker tracker;
	CHECK(tracker.TryStart(1, 10.0, 0.5));
	CHECK_FALSE(tracker.TryStart(1, 10.2, 0.5)); // too soon
	CHECK(tracker.TryStart(2, 10.2, 0.5));       // another sound is not held
	CHECK_FALSE(tracker.TryStart(1, 10.49, 0.5));
	CHECK(tracker.TryStart(1, 10.5, 0.5));       // exactly the cooldown later
	CHECK_FALSE(tracker.TryStart(1, 10.6, 0.5)); // and the clock restarts from that one
}

TEST_CASE("A cooldown of zero or less, or NaN, records nothing and always allows", "[audio][mixing][limit]")
{
	using engine::audio::CooldownTracker;
	CooldownTracker tracker;
	for (const double cooldown : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()})
	{
		CHECK(tracker.TryStart(7, 1.0, cooldown));
		CHECK(tracker.TryStart(7, 1.0, cooldown));
	}
	CHECK(tracker.Size() == 0);
}

TEST_CASE("The cooldown table drops expired entries and stays bounded", "[audio][mixing][limit]")
{
	using engine::audio::CooldownTracker;
	CooldownTracker tracker;
	CHECK(tracker.TryStart(1, 0.0, 1.0));
	CHECK(tracker.TryStart(2, 5.0, 1.0)); // the first has expired by now and is dropped
	CHECK(tracker.Size() == 1);
	for (std::uint64_t key = 100; key < 100 + 3 * CooldownTracker::kMax; ++key)
		CHECK(tracker.TryStart(key, 5.0, 10.0));
	CHECK(tracker.Size() <= CooldownTracker::kMax);
	tracker.Clear();
	CHECK(tracker.Size() == 0);
}

TEST_CASE("A volume fade steps toward its target without overshooting", "[audio][mixing][fade]")
{
	using engine::audio::StepToward;
	CHECK_THAT(StepToward(1.0f, 0.0f, 0.25f), WithinAbs(0.75f, 1e-6));
	CHECK_THAT(StepToward(0.0f, 1.0f, 0.25f), WithinAbs(0.25f, 1e-6));
	CHECK(StepToward(0.9f, 1.0f, 5.0f) == 1.0f);
	CHECK(StepToward(0.1f, 0.0f, 5.0f) == 0.0f);
	CHECK(StepToward(0.4f, 0.0f, 0.0f) == 0.4f);
	CHECK(StepToward(0.4f, 0.0f, -1.0f) == 0.4f);
	CHECK(StepToward(0.4f, 0.0f, std::numeric_limits<float>::quiet_NaN()) == 0.4f);
	CHECK(StepToward(0.5f, 0.5f, 1.0f) == 0.5f);
}

TEST_CASE("The voice bus follows the first four, so their values do not move", "[audio][mixing]")
{
	using engine::audio::Bus;
	CHECK(static_cast<int>(Bus::Music) == 0);
	CHECK(static_cast<int>(Bus::Sfx) == 1);
	CHECK(static_cast<int>(Bus::Ui) == 2);
	CHECK(static_cast<int>(Bus::Jingle) == 3);
	CHECK(static_cast<int>(Bus::Voice) == 4);
	CHECK(engine::audio::kBusCount == 5);
}

TEST_CASE("A looping sound is topped up only when the queue runs low", "[audio][mixing][loop]")
{
	using engine::audio::LoopCopiesToQueue;
	// 4-second target, 1.5-second low water, 1-second sound (in bytes, 100 a second to keep it plain).
	CHECK(LoopCopiesToQueue(0, 100, 150, 400) == 4);
	CHECK(LoopCopiesToQueue(100, 100, 150, 400) == 3);
	CHECK(LoopCopiesToQueue(149, 100, 150, 400) == 3);
	CHECK(LoopCopiesToQueue(150, 100, 150, 400) == 0); // enough queued
	CHECK(LoopCopiesToQueue(0, 1000, 150, 400) == 1);  // a sound longer than the target: one copy at a time
	CHECK(LoopCopiesToQueue(0, 0, 150, 400) == 0);     // nothing to repeat
	CHECK(LoopCopiesToQueue(0, 1, 150, 1000000) == engine::audio::kMaxLoopCopies);
}
