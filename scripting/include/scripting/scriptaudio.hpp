#pragma once

#include <string>

#include "audio/mixing.hpp"

// What Lua's `Audio` table talks to. The scripting module links only engine::core, which has no audio device, so
// the device sits behind this interface: a game gives the ScriptManager one with SetAudio. Most games use
// DeviceScriptAudio (scripting/devicescriptaudio.hpp), which plays through an audio::AudioDevice; a test can give a
// recording one. Provisional, like the rest of the scripting module.
//
// Sounds and music are named by asset path, as everywhere in scripts. What the path means is the implementation's
// business (the device one reads sounds through the AssetSource and music as a file path).
namespace engine::scripting
{
	class ScriptAudio
	{
	public:
		ScriptAudio() = default;
		ScriptAudio(const ScriptAudio&) = delete;
		ScriptAudio& operator=(const ScriptAudio&) = delete;
		ScriptAudio(ScriptAudio&&) = delete;
		ScriptAudio& operator=(ScriptAudio&&) = delete;
		virtual ~ScriptAudio() = default;

		// False when there is no sound output (no device); everything else then does nothing.
		[[nodiscard]] virtual bool IsAvailable() const = 0;

		// Starts a sound. A handle with serial 0 means nothing started (missing file, limited, no device).
		virtual audio::VoiceHandle Play(const std::string& asset, const audio::PlayOptions& options) = 0;
		virtual void StopVoice(audio::VoiceHandle handle, float fadeSeconds) = 0;
		virtual void FadeVoice(audio::VoiceHandle handle, float level, float seconds) = 0;
		[[nodiscard]] virtual bool IsVoicePlaying(audio::VoiceHandle handle) const = 0;

		virtual bool PlayMusic(const std::string& asset, float fadeSeconds, std::string& error) = 0;
		virtual void StopMusic(float fadeSeconds) = 0;
		[[nodiscard]] virtual bool IsMusicPlaying() const = 0;

		// The mixer: one volume per bus (the "groups": Music, Sfx, Ui, Jingle, Voice) and a master.
		virtual void SetBusVolume(audio::Bus bus, float volume) = 0;
		[[nodiscard]] virtual float BusVolume(audio::Bus bus) const = 0;
		virtual void FadeBusVolume(audio::Bus bus, float volume, float seconds) = 0;
		virtual void SetMasterVolume(float volume) = 0;
		[[nodiscard]] virtual float MasterVolume() const = 0;
	};
} // namespace engine::scripting
