#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "audio/mixing.hpp"

// Only forward-declared: see graphics/renderer.hpp. Only engine .cpp files include <SDL3/...>.
struct SDL_AudioStream;

namespace engine::audio
{
	struct Sound;
	class MusicTrack;

	// Owns SDL's audio subsystem and the default playback device, and plays Sounds on it, several at once, in three
	// buses (music, effects, UI, jingles, voice) with a volume each. If there is no device (a machine without sound, a
	// CI runner), the reason is logged once and everything does nothing, so a game runs the same with or without sound.
	class AudioDevice
	{
		static constexpr std::size_t kVoices = 32; // sounds that can play at the same time

		struct Voice
		{
			SDL_AudioStream* stream = nullptr;
			Bus bus = Bus::Sfx;
			int priority = 0;
			std::uint64_t serial = 0;
			float volume = 1.0f;
			std::uint64_t key = 0; // PlayOptions::limitKey, resolved
			// Looping (Provisional): the sound is kept so Update can queue more of it before the stream runs dry.
			bool loop = false;
			std::vector<float> loopSamples;
			int loopRate = 44100;
			int loopChannels = 1;
			// A fade of the voice on its own (FadeVoice, StopVoice): a level multiplying its volume.
			float fadeLevel = 1.0f;
			float fadeTarget = 1.0f;
			float fadePerSecond = 0.0f;
			bool fading = false;
			bool stopWhenFaded = false;
		};
		struct BusFade
		{
			bool active = false;
			float target = 1.0f;
			float perSecond = 0.0f;
		};

		std::uint32_t device = 0; // SDL_AudioDeviceID; 0 when there is none
		std::array<Voice, kVoices> voices{};
		std::uint64_t nextSerial = 1;
		std::uint32_t randomState = 0x9e3779b9u; // for pitch variance
		std::array<float, kBusCount> busVolumes = []
		{
			std::array<float, kBusCount> all{};
			all.fill(1.0f);
			return all;
		}();
		std::array<BusFade, kBusCount> busFades{};
		CooldownTracker cooldowns;
		DuckSettings duckSettings;
		float duckGain = 1.0f; // what the music is scaled by now (1 when no jingle plays)
		std::chrono::steady_clock::time_point lastUpdate{};
		float masterVolume = 1.0f;
		bool subsystemStarted = false;

		std::unique_ptr<MusicTrack> music;                // what is playing now
		std::vector<std::unique_ptr<MusicTrack>> leaving; // fading out; removed once silent
		std::filesystem::path musicPath;

		[[nodiscard]] bool IsBusy(const Voice& voice) const;
		void ApplyGain(const Voice& voice) const;
		[[nodiscard]] Voice* Find(VoiceHandle handle) noexcept;
		[[nodiscard]] const Voice* Find(VoiceHandle handle) const noexcept;
		void StopNow(Voice& voice);
		void TopUpLoop(Voice& voice);
		void UpdateVoices(float seconds);
		void ApplyMusicVolume() const;
		PlayCounters counters;
		void ReapMusic();
		float NextRandom();

	public:
		// Opens the default playback device. Needs SDL started (Application's SdlScope).
		AudioDevice();
		~AudioDevice();

		AudioDevice(const AudioDevice&) = delete;
		AudioDevice& operator=(const AudioDevice&) = delete;
		AudioDevice(AudioDevice&&) = delete;
		AudioDevice& operator=(AudioDevice&&) = delete;

		// False if no device could be opened; everything is then silent.
		[[nodiscard]] bool IsAvailable() const noexcept { return device != 0; }

		// Starts sound now, alongside whatever is playing. A sound over its PlayOptions::maxInstances or still in its
		// cooldownSeconds is not started and is counted in Counters().limited. With every voice busy, it replaces the
		// oldest of the lowest priority, or is dropped if all of them matter more (see ChooseVoice). The samples are
		// copied, so sound needn't outlive the call. The sound plays at its own sample rate and channel count; SDL
		// converts.
		// Returns a handle to the voice (Provisional; callers that ignore it are unaffected), which is empty (false) if
		// nothing was started. With PlayOptions::loop the sound repeats until StopVoice.
		VoiceHandle Play(const Sound& sound, const PlayOptions& options = {});

		// Provisional: stops the sound `handle` names, fading it out over `fadeSeconds` first (0 or less stops it at
		// once). Does nothing for a handle whose sound has ended or whose voice was taken by another sound. Fades
		// advance in Update().
		void StopVoice(VoiceHandle handle, float fadeSeconds = 0.0f);
		// Provisional: moves the sound's own level (0 to 1, on top of its volume and its bus) to `level` in a straight
		// line over `seconds`; 0 seconds or less sets it at once. A fade of a looping sound to 0 does not stop it
		// (use StopVoice for that).
		void FadeVoice(VoiceHandle handle, float level, float seconds);
		// Provisional: true while the sound `handle` names is still playing (a looping one, until it is stopped or, if Update() is not called for several seconds, runs dry).
		[[nodiscard]] bool IsVoicePlaying(VoiceHandle handle) const noexcept;

		// How many sounds were started, cut off an older one, or were dropped for lack of a voice since the last reset
		// (see PlayCounters). A game that floods the mixer reads these to see how much it is losing.
		[[nodiscard]] const PlayCounters& Counters() const noexcept { return counters; }
		void ResetCounters() noexcept { counters = {}; }

		// The volume of a bus, 0 to 1, applied at once to what is playing on it. And a master volume over all of them.
		void SetBusVolume(Bus bus, float volume);
		[[nodiscard]] float BusVolume(Bus bus) const noexcept;
		// Provisional: moves a bus's volume to `volume` in a straight line over `seconds` (a fade out when going
		// down, in when going up), from wherever it is now. 0 seconds or less sets it at once. SetBusVolume on the
		// same bus cancels a fade under way. The fade advances in Update(), so call that once a frame.
		void FadeBusVolume(Bus bus, float volume, float seconds);
		[[nodiscard]] bool IsBusFading(Bus bus) const noexcept;
		void SetMasterVolume(float volume);
		[[nodiscard]] float MasterVolume() const noexcept { return masterVolume; }

		// How far, and how fast, the music gives way while a sound on Bus::Jingle plays (see DuckSettings).
		void SetDuck(const DuckSettings& settings);
		[[nodiscard]] const DuckSettings& Duck() const noexcept { return duckSettings; }
		// What the music is scaled by right now because of ducking: 1 for none. For tests and meters.
		[[nodiscard]] float DuckGain() const noexcept { return duckGain; }

		// Call once a frame: removes the tracks that have finished fading out, which would otherwise keep their stream
		// and decoder until the next PlayMusic or StopMusic, and moves the music's ducking along by the time since the
		// last call. (Without calls the music is not ducked or let back up.)
		void Update();
		// How many tracks are still fading out, for tests.
		[[nodiscard]] std::size_t FadingTrackCount() const noexcept { return leaving.size(); }

		// Starts music from an .ogg (Ogg Vorbis, streamed from memory in small pieces on the audio thread) or a .wav
		// (decoded once, so a long one costs memory; Provisional), and looped. Any other extension is refused with
		// an error that says so.
		// Any music already playing fades out over the same time as the new one fades in (a crossfade); with none, the
		// new one just fades in. Asking for the music that is already playing does nothing. Returns false, with the
		// reason in `error`, if the file can't be played (the old music then carries on).
		bool PlayMusic(const std::filesystem::path& path, float fadeSeconds, std::string& error);
		// Fades the music out and stops it. A fade of 0 seconds stops it at once.
		void StopMusic(float fadeSeconds);
		[[nodiscard]] bool IsMusicPlaying() const noexcept;
	};
} // namespace engine::audio
