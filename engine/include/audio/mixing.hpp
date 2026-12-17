#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The decisions a mixer makes, as pure functions: which voice a new sound takes, what a bus's volume does to a
// voice's gain, how far a pitch varies, and the gains of a crossfade. No SDL, so the tests can check them.
namespace engine::audio
{
	// Sounds are mixed in groups, each with its own volume (a music, effects and UI volume slider).
	enum class Bus : std::uint8_t
	{
		Music,
		Sfx,
		Ui,
		Jingle, // short fanfares (a level-up, an item): while one plays the music is ducked, see DuckSettings
		Voice,  // spoken lines (Provisional, added after the first four so their values stay put)
		Count
	};
	inline constexpr std::size_t kBusCount = static_cast<std::size_t>(Bus::Count);

	struct PlayOptions
	{
		Bus bus = Bus::Sfx;
		float volume = 1.0f;        // 0 to 1, before the bus volume
		float pitchVariance = 0.0f; // 0 for none; 0.1 plays at a random speed between 0.9 and 1.1 of normal
		int priority = 0;           // a sound with a higher priority may cut off one with a lower

		// Provisional: a limit on how often this sound plays, for one a game fires in floods (a footstep, a hit).
		// A sound is told apart by `limitKey`; 0 (the default) uses the address of its sample data, so one Sound
		// object counts as one sound. Give your own key to share a limit across several Sounds.
		int maxInstances = 0;         // at most this many of it playing at once; 0 for no limit
		float cooldownSeconds = 0.0f; // no new one sooner than this after the last started; 0 for none
		std::uint64_t limitKey = 0;

		// Provisional: play the sound over and over, without a gap, until StopVoice (room ambience, an engine hum).
		// Play returns the VoiceHandle to stop or fade it with. A looping sound holds a voice for as long as it
		// plays, so give it a priority above the short sounds (or it is the oldest of the lowest and gets cut off
		// first), and call AudioDevice::Update() once a frame: that is what keeps the loop topped up.
		bool loop = false;
	};

	// Provisional: names one playing sound, returned by AudioDevice::Play. It stays safe to use after the sound ends or
	// its voice is taken by another sound: the calls that take one then do nothing, and IsVoicePlaying says false.
	struct VoiceHandle
	{
		std::uint32_t index = 0;
		std::uint64_t serial = 0; // 0 means no sound was started (refused, dropped, or no audio device)

		[[nodiscard]] explicit operator bool() const noexcept { return serial != 0; }
	};

	// Provisional: how many copies of a looping sound to queue for a voice that has `queuedBytes` waiting. None while
	// at least `lowWaterBytes` are queued; otherwise enough whole copies of `soundBytes` to reach `targetBytes`, and at
	// least one (at most kMaxLoopCopies). 0 when the sound has no bytes.
	inline constexpr std::size_t kMaxLoopCopies = 64;
	[[nodiscard]] std::size_t LoopCopiesToQueue(std::size_t queuedBytes, std::size_t soundBytes,
	                                            std::size_t lowWaterBytes, std::size_t targetBytes) noexcept;

	// What the mixer knows of each voice when it has to pick one for a new sound.
	struct VoiceState
	{
		bool usable = true; // false for a voice whose stream could not be made: never chosen
		bool busy = false;
		int priority = 0;
		std::uint64_t serial = 0; // counts up with each sound started, so a smaller one is older
	};

	// The voice a new sound with this priority should use: a free one, else the oldest of the voices with the lowest
	// priority, provided that priority is no higher than the new sound's. Returns voices.size() when every voice is
	// busy with something more important (or unusable), and the new sound is dropped.
	[[nodiscard]] std::size_t ChooseVoice(std::span<const VoiceState> voices, int priority) noexcept;

	// How many sounds Play has handled: started on a free voice, started by cutting off an older one (stolen), or
	// refused because every voice was busy with something more important (dropped). Counted since the last reset.
	struct PlayCounters
	{
		std::uint64_t played = 0; // started, whether or not a voice was stolen
		std::uint64_t stolen = 0; // the part of `played` that cut off a playing sound
		std::uint64_t dropped = 0;
		std::uint64_t limited = 0; // refused by maxInstances or cooldownSeconds (Provisional); not counted in `dropped`

		// Records one Play: `voice` is what ChooseVoice returned for `voices` (voices.size() means dropped).
		void Record(std::span<const VoiceState> voices, std::size_t voice) noexcept;
	};

	// Provisional: the instance limit on one sound (PlayOptions::maxInstances). `playing` is how many voices are busy
	// with that sound now. True if a new one may start (maxInstances of 0 or less is no limit).
	[[nodiscard]] constexpr bool UnderInstanceLimit(std::size_t playing, int maxInstances) noexcept
	{
		return maxInstances <= 0 || playing < static_cast<std::size_t>(maxInstances);
	}

	// Provisional: remembers when each limited sound may next start, so a cooldown holds after the sound has ended
	// and its voice been reused. Times are seconds on any steady clock. Expired entries are dropped as it goes, and
	// past kMax the one expiring soonest goes first.
	class CooldownTracker
	{
	public:
		static constexpr std::size_t kMax = 64;

		// True, and records the cooldown, if `key` may start at `now`; false if its last one started less than
		// `cooldown` seconds ago. A cooldown of 0 or less (or NaN) always allows it and records nothing.
		[[nodiscard]] bool TryStart(std::uint64_t key, double now, double cooldown);
		void Clear() noexcept { entries.clear(); }
		[[nodiscard]] std::size_t Size() const noexcept { return entries.size(); }

	private:
		struct Entry
		{
			std::uint64_t key;
			double until;
		};
		std::vector<Entry> entries;
	};

	// Provisional: one step of a volume fade, from `current` toward `target` by at most `maxDelta` (0, negative or
	// NaN is no movement). Never overshoots.
	[[nodiscard]] float StepToward(float current, float target, float maxDelta) noexcept;

	// Mixer maths, Internal (docs/api-stability.md). The old names in engine::audio forward for one release.
	namespace detail
	{
		// A volume is kept between 0 and 1; anything else (including NaN) becomes 0 or 1 rather than going on to SDL.
		[[nodiscard]] float ClampVolume(float volume) noexcept;
	} // namespace detail

	// The gain of one voice: the sound's own volume times its bus's volume times the master volume.
	[[nodiscard]] float VoiceGain(float volume, float busVolume, float masterVolume) noexcept;

	namespace detail
	{
		// The playback speed for a sound with this pitchVariance. random is in [0, 1]; 0.5 gives exactly 1. The ratio
		// stays within SDL's limits.
		[[nodiscard]] float PitchRatio(float pitchVariance, float random) noexcept;
	} // namespace detail

	// How the music gives way to a jingle: while any sound on Bus::Jingle plays, the music's gain falls to `level` (0
	// to 1, of what it would be) over `attackSeconds`, and comes back over `releaseSeconds` once the jingle is over. A
	// time of 0 or less is instant. The Music bus volume and the master volume apply on top.
	struct DuckSettings
	{
		float level = 0.3f;
		float attackSeconds = 0.08f;
		float releaseSeconds = 0.8f;
	};

	// The duck gain (1 for none) after `seconds`, from `current`: falling toward settings.level while `active`, rising
	// toward 1 when not, each as a straight line at the speed that crosses the whole range in the attack or release
	// time. Never overshoots, and NaN or negative inputs are treated as no time passing.
	[[nodiscard]] float StepDuck(float current, bool active, const DuckSettings& settings, float seconds) noexcept;

	// Equal-power crossfade at progress t (0 to 1, clamped): the gain of the track going out and of the one coming in.
	// out^2 + in^2 is always 1, so the loudness stays level, and both are smooth at the ends.
	namespace detail
	{
		struct CrossfadeGains
		{
			float out = 1.0f;
			float in = 0.0f;
		};
		[[nodiscard]] CrossfadeGains Crossfade(float t) noexcept;

		// Where a fade is after `elapsed` of `total` frames, on the way from `from` to `to`, as a straight line. A
		// total of 0 is already at `to`.
		[[nodiscard]] float FadeGain(float from, float to, std::uint64_t elapsed, std::uint64_t total) noexcept;
	} // namespace detail

	// Like FadeGain, but along the equal-power curves of Crossfade: a fade up follows `in` and a fade down follows
	// `out`, so one track going down while another goes up over the same time keeps the loudness level. The ends are
	// exactly `from` and `to`.
	[[nodiscard]] float EqualPowerFade(float from, float to, std::uint64_t elapsed, std::uint64_t total) noexcept;

	// Forwarders for the names that moved into detail.
	[[deprecated("moved to engine::audio::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline float ClampVolume(float volume) noexcept
	{
		return detail::ClampVolume(volume);
	}
	[[deprecated("moved to engine::audio::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline float PitchRatio(float pitchVariance, float random) noexcept
	{
		return detail::PitchRatio(pitchVariance, random);
	}
	using CrossfadeGains
	    [[deprecated("moved to engine::audio::detail (Internal); removed in the next minor release")]] =
	        detail::CrossfadeGains;
	[[deprecated("moved to engine::audio::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline detail::CrossfadeGains Crossfade(float t) noexcept
	{
		return detail::Crossfade(t);
	}
	[[deprecated("moved to engine::audio::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline float FadeGain(float from, float to, std::uint64_t elapsed, std::uint64_t total) noexcept
	{
		return detail::FadeGain(from, to, elapsed, total);
	}
} // namespace engine::audio
