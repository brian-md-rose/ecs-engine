#include "audio/audiodevice.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "audio/mixing.hpp"
#include "audio/music.hpp"
#include "audio/sound.hpp"

namespace engine::audio
{
	AudioDevice::AudioDevice()
	{
		if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
			            "SDL_InitSubSystem(SDL_INIT_AUDIO) failed, playing without sound: %s", SDL_GetError());
			return;
		}
		subsystemStarted = true;

		// Stereo, so a stereo file keeps its sides; a mono sound is played on both.
		const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kSampleRate};
		device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
		if (device == 0)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SDL_OpenAudioDevice failed, playing without sound: %s",
			            SDL_GetError());
			return;
		}

		// One stream per voice, all bound to the device, which mixes them. Each converts what it is
		// given (see Play) to the device's format.
		const SDL_AudioSpec input{SDL_AUDIO_F32, 1, kSampleRate};
		for (Voice& voice : voices)
		{
			voice.stream = SDL_CreateAudioStream(&input, &spec);
			if (voice.stream == nullptr)
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateAudioStream failed: %s", SDL_GetError());
				continue;
			}
			if (!SDL_BindAudioStream(device, voice.stream))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_BindAudioStream failed: %s", SDL_GetError());
				SDL_DestroyAudioStream(voice.stream);
				voice.stream = nullptr;
			}
		}
	}

	AudioDevice::~AudioDevice()
	{
		// Music first: its streams call back into the decoder until they are destroyed.
		leaving.clear();
		music.reset();
		for (const Voice& voice : voices)
		{
			if (voice.stream != nullptr) SDL_DestroyAudioStream(voice.stream); // unbinds it too
		}
		if (device != 0) SDL_CloseAudioDevice(device);
		if (subsystemStarted) SDL_QuitSubSystem(SDL_INIT_AUDIO);
	}

	bool AudioDevice::IsBusy(const Voice& voice) const
	{
		return voice.stream != nullptr && SDL_GetAudioStreamQueued(voice.stream) > 0;
	}

	void AudioDevice::ApplyGain(const Voice& voice) const
	{
		const float gain =
		    VoiceGain(voice.volume * voice.fadeLevel, busVolumes[static_cast<std::size_t>(voice.bus)], masterVolume);
		SDL_SetAudioStreamGain(voice.stream, gain);
	}

	void AudioDevice::ApplyMusicVolume() const
	{
		const float volume = VoiceGain(duckGain, busVolumes[static_cast<std::size_t>(Bus::Music)], masterVolume);
		if (music) music->SetVolume(volume);
		for (const auto& track : leaving)
			track->SetVolume(volume);
	}

	float AudioDevice::NextRandom()
	{
		// xorshift32: plenty for picking a pitch.
		randomState ^= randomState << 13;
		randomState ^= randomState >> 17;
		randomState ^= randomState << 5;
		return static_cast<float>(randomState >> 8) / static_cast<float>(1u << 24);
	}

	VoiceHandle AudioDevice::Play(const Sound& sound, const PlayOptions& options)
	{
		if (device == 0 || sound.samples.empty() || sound.sampleRate < 1 || sound.channels < 1) return {};
		const auto busIndex = static_cast<std::size_t>(options.bus);
		if (busIndex >= kBusCount) return {};

		// The per-sound limits (Provisional): too many of it playing, or one too soon after the last.
		const std::uint64_t key =
		    options.limitKey != 0 ? options.limitKey
		                          // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
		                          : static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(sound.samples.data()));
		if (options.maxInstances > 0)
		{
			std::size_t playing = 0;
			for (const Voice& v : voices)
			{
				if (v.key == key && IsBusy(v)) ++playing;
			}
			if (!UnderInstanceLimit(playing, options.maxInstances))
			{
				++counters.limited;
				return {};
			}
		}
		const double nowSeconds =
		    std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		if (!cooldowns.TryStart(key, nowSeconds, static_cast<double>(options.cooldownSeconds)))
		{
			++counters.limited;
			return {};
		}

		// Which voice: a free one, or else the oldest of the least important, if the sound matters as much as it.
		std::array<VoiceState, kVoices> states{};
		for (std::size_t i = 0; i < kVoices; ++i)
		{
			states[i] = {.usable = voices[i].stream != nullptr,
			             .busy = IsBusy(voices[i]),
			             .priority = voices[i].priority,
			             .serial = voices[i].serial};
		}
		const std::size_t index = ChooseVoice(states, options.priority);
		counters.Record(states, index);
		if (index >= kVoices) return {};
		Voice& voice = voices[index];
		StopNow(voice); // clears the stream and ends any loop, so an early return below can't revive it

		// The stream takes the sound's own format and SDL resamples and remixes it for the device.
		const SDL_AudioSpec input{SDL_AUDIO_F32, sound.channels, sound.sampleRate};
		if (!SDL_SetAudioStreamFormat(voice.stream, &input, nullptr))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetAudioStreamFormat failed: %s", SDL_GetError());
			return {};
		}
		const std::size_t byteCount = sound.samples.size() * sizeof(float);
		if (byteCount > static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return {}; // too big to hand SDL at once
		voice.bus = options.bus;
		voice.priority = options.priority;
		voice.serial = nextSerial++;
		voice.key = key;
		voice.volume = detail::ClampVolume(options.volume);
		voice.fadeLevel = 1.0f;
		voice.fading = false;
		voice.stopWhenFaded = false;
		voice.loop = options.loop;
		std::vector<float>().swap(voice.loopSamples); // release a previous loop's memory
		if (options.loop)
		{
			// Kept so Update can queue more before the stream runs dry. A very short sound is repeated into a buffer of
			// about half a second, so a top-up is a few calls and not hundreds.
			voice.loopSamples = sound.samples;
			const std::size_t minSamples =
			    static_cast<std::size_t>(sound.sampleRate) * static_cast<std::size_t>(sound.channels) / 2;
			while (voice.loopSamples.size() < minSamples)
				voice.loopSamples.insert(voice.loopSamples.end(), sound.samples.begin(), sound.samples.end());
			voice.loopRate = sound.sampleRate;
			voice.loopChannels = sound.channels;
		}
		ApplyGain(voice);
		const float ratio =
		    options.pitchVariance > 0.0f ? detail::PitchRatio(options.pitchVariance, NextRandom()) : 1.0f;
		SDL_SetAudioStreamFrequencyRatio(voice.stream, ratio);

		if (!SDL_PutAudioStreamData(voice.stream, sound.samples.data(), static_cast<int>(byteCount)))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_PutAudioStreamData failed: %s", SDL_GetError());
		}
		else if (!voice.loop && !SDL_FlushAudioStream(voice.stream))
		{
			// Without the flush a resampled sound's last few frames stay queued, and the voice looks busy for good (see
			// IsBusy). A loop is not flushed: more of it follows, and a flush would break the join.
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_FlushAudioStream failed: %s", SDL_GetError());
		}
		if (voice.loop) TopUpLoop(voice);
		return {.index = static_cast<std::uint32_t>(index), .serial = voice.serial};
	}

	AudioDevice::Voice* AudioDevice::Find(VoiceHandle handle) noexcept
	{
		if (!handle || handle.index >= kVoices || voices[handle.index].serial != handle.serial) return nullptr;
		return &voices[handle.index];
	}

	const AudioDevice::Voice* AudioDevice::Find(VoiceHandle handle) const noexcept
	{
		if (!handle || handle.index >= kVoices || voices[handle.index].serial != handle.serial) return nullptr;
		return &voices[handle.index];
	}

	bool AudioDevice::IsVoicePlaying(VoiceHandle handle) const noexcept
	{
		const Voice* voice = Find(handle);
		return voice != nullptr && voice->stream != nullptr && IsBusy(*voice);
	}

	void AudioDevice::StopNow(Voice& voice)
	{
		if (voice.stream != nullptr) SDL_ClearAudioStream(voice.stream);
		voice.loop = false;
		std::vector<float>().swap(voice.loopSamples); // give the memory back
		voice.fading = false;
		voice.stopWhenFaded = false;
	}

	void AudioDevice::StopVoice(VoiceHandle handle, float fadeSeconds)
	{
		Voice* voice = Find(handle);
		if (voice == nullptr) return;
		if (!(fadeSeconds > 0.0f))
		{
			StopNow(*voice);
			return;
		}
		voice->fading = true;
		voice->stopWhenFaded = true;
		voice->fadeTarget = 0.0f;
		voice->fadePerSecond = voice->fadeLevel / fadeSeconds;
	}

	void AudioDevice::FadeVoice(VoiceHandle handle, float level, float seconds)
	{
		Voice* voice = Find(handle);
		if (voice == nullptr) return;
		const float target = detail::ClampVolume(level);
		voice->stopWhenFaded = false;
		if (!(seconds > 0.0f) || target == voice->fadeLevel)
		{
			voice->fading = false;
			voice->fadeLevel = target;
			if (voice->stream != nullptr) ApplyGain(*voice);
			return;
		}
		voice->fading = true;
		voice->fadeTarget = target;
		voice->fadePerSecond = std::abs(target - voice->fadeLevel) / seconds;
	}

	void AudioDevice::TopUpLoop(Voice& voice)
	{
		if (!voice.loop || voice.stream == nullptr || voice.loopSamples.empty()) return;
		// Keep a few seconds queued, so a slow frame doesn't make a gap; the queue is counted in the input format.
		const auto bytesPerSecond =
		    static_cast<std::size_t>(voice.loopRate) * static_cast<std::size_t>(voice.loopChannels) * sizeof(float);
		const std::size_t soundBytes = voice.loopSamples.size() * sizeof(float);
		const int queued = SDL_GetAudioStreamQueued(voice.stream);
		const std::size_t copies = LoopCopiesToQueue(queued > 0 ? static_cast<std::size_t>(queued) : 0, soundBytes,
		                                             bytesPerSecond * 3 / 2, bytesPerSecond * 4);
		if (soundBytes > static_cast<std::size_t>(std::numeric_limits<int>::max())) return;
		for (std::size_t i = 0; i < copies; ++i)
		{
			if (!SDL_PutAudioStreamData(voice.stream, voice.loopSamples.data(), static_cast<int>(soundBytes)))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_PutAudioStreamData failed: %s", SDL_GetError());
				return;
			}
		}
	}

	void AudioDevice::UpdateVoices(float seconds)
	{
		for (Voice& voice : voices)
		{
			if (voice.stream == nullptr) continue;
			if (voice.fading)
			{
				voice.fadeLevel = StepToward(voice.fadeLevel, voice.fadeTarget, voice.fadePerSecond * seconds);
				if (voice.fadeLevel == voice.fadeTarget)
				{
					voice.fading = false;
					if (voice.stopWhenFaded)
					{
						StopNow(voice);
						continue;
					}
				}
				ApplyGain(voice);
			}
			TopUpLoop(voice);
		}
	}

	void AudioDevice::SetBusVolume(Bus bus, float volume)
	{
		const auto index = static_cast<std::size_t>(bus);
		if (index >= kBusCount) return;
		busVolumes[index] = detail::ClampVolume(volume);
		busFades[index].active = false;
		if (device == 0) return;
		for (const Voice& voice : voices)
		{
			if (voice.stream != nullptr && voice.bus == bus) ApplyGain(voice);
		}
		if (bus == Bus::Music) ApplyMusicVolume();
	}

	void AudioDevice::FadeBusVolume(Bus bus, float volume, float seconds)
	{
		const auto index = static_cast<std::size_t>(bus);
		if (index >= kBusCount) return;
		const float target = detail::ClampVolume(volume);
		if (!(seconds > 0.0f) || target == busVolumes[index])
		{
			SetBusVolume(bus, target);
			return;
		}
		busFades[index] = {
		    .active = true, .target = target, .perSecond = std::abs(target - busVolumes[index]) / seconds};
	}

	bool AudioDevice::IsBusFading(Bus bus) const noexcept
	{
		const auto index = static_cast<std::size_t>(bus);
		return index < kBusCount && busFades[index].active;
	}

	float AudioDevice::BusVolume(Bus bus) const noexcept
	{
		const auto index = static_cast<std::size_t>(bus);
		return index < kBusCount ? busVolumes[index] : 0.0f;
	}

	void AudioDevice::SetMasterVolume(float volume)
	{
		masterVolume = detail::ClampVolume(volume);
		if (device == 0) return;
		for (const Voice& voice : voices)
		{
			if (voice.stream != nullptr) ApplyGain(voice);
		}
		ApplyMusicVolume();
	}

	void AudioDevice::ReapMusic()
	{
		std::erase_if(leaving, [](const std::unique_ptr<MusicTrack>& track)
		{
			return track->IsSilent();
		});
	}

	void AudioDevice::SetDuck(const DuckSettings& settings)
	{
		duckSettings = settings;
		duckSettings.level = detail::ClampVolume(settings.level);
	}

	void AudioDevice::Update()
	{
		ReapMusic();
		const auto now = std::chrono::steady_clock::now();
		// The first call has no earlier one; a long gap (a pause, a breakpoint) counts as a quarter second at most.
		const float seconds = lastUpdate == std::chrono::steady_clock::time_point{}
		                          ? 0.0f
		                          : std::min(0.25f, std::chrono::duration<float>(now - lastUpdate).count());
		lastUpdate = now;
		for (std::size_t i = 0; i < kBusCount; ++i)
		{
			const BusFade fade = busFades[i]; // a copy: SetBusVolume ends the fade
			if (!fade.active) continue;
			const float next = StepToward(busVolumes[i], fade.target, fade.perSecond * seconds);
			SetBusVolume(static_cast<Bus>(i), next); // ends the fade, so put it back unless it has arrived
			if (next != fade.target) busFades[i] = fade;
		}
		if (device == 0) return;
		UpdateVoices(seconds);
		bool jingle = false;
		for (const Voice& voice : voices)
			jingle = jingle || (voice.bus == Bus::Jingle && IsBusy(voice));
		const float next = StepDuck(duckGain, jingle, duckSettings, seconds);
		if (next != duckGain)
		{
			duckGain = next;
			ApplyMusicVolume();
		}
	}

	bool AudioDevice::PlayMusic(const std::filesystem::path& path, float fadeSeconds, std::string& error)
	{
		error.clear();
		if (device == 0)
		{
			error = "no audio device";
			return false;
		}
		ReapMusic();
		if (music && !music->IsSilent() && path == musicPath)
			return true; // already playing (a track that died is restarted)

		std::unique_ptr<MusicTrack> next = MusicTrack::Open(device, path, error);
		if (!next) return false;

		// The crossfade: the old track out and the new one in, over the same time.
		if (music)
		{
			music->FadeTo(0.0f, fadeSeconds);
			leaving.push_back(std::move(music));
		}
		music = std::move(next);
		musicPath = path;
		ApplyMusicVolume();
		music->FadeTo(1.0f, fadeSeconds);
		return true;
	}

	bool AudioDevice::IsMusicPlaying() const noexcept
	{
		return music != nullptr && !music->IsSilent();
	}

	void AudioDevice::StopMusic(float fadeSeconds)
	{
		if (device == 0 || !music) return;
		if (fadeSeconds <= 0.0f)
		{
			music.reset();
		}
		else
		{
			music->FadeTo(0.0f, fadeSeconds);
			leaving.push_back(std::move(music));
		}
		musicPath.clear();
		ReapMusic();
	}
} // namespace engine::audio
