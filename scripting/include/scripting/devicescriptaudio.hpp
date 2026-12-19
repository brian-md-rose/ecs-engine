#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>

#include "audio/audiodevice.hpp"
#include "audio/soundfile.hpp"
#include "core/assetsource.hpp"
#include "core/log.hpp"
#include "scripting/scriptaudio.hpp"

// ScriptAudio over an audio::AudioDevice: `manager.SetAudio(&bridge)` with `DeviceScriptAudio bridge{device}` makes
// Lua's `Audio.Play("assets/sounds/jump.wav")` play through the device. Header-only so the scripting library itself
// stays free of the platform; a game that includes this links engine::platform, as it does for the device anyway.
//
// Sounds are read through the AssetSource (so from a pack too) on first use and kept; a file that cannot be read is
// logged once and not tried again. Music is passed to AudioDevice::PlayMusic as a file path.
namespace engine::scripting
{
	class DeviceScriptAudio final : public ScriptAudio
	{
		audio::AudioDevice* device;
		std::unordered_map<std::string, audio::Sound> sounds;
		std::unordered_set<std::string> failed;

		// nullptr for a sound that can't be loaded.
		const audio::Sound* Find(const std::string& asset)
		{
			if (const auto found = sounds.find(asset); found != sounds.end()) return &found->second;
			if (failed.contains(asset)) return nullptr;
			const core::BytesResult bytes = core::ReadAssetBytes(asset, audio::kMaxSoundFileBytes);
			std::string error = bytes.error;
			if (bytes.bytes)
			{
				audio::SoundResult loaded = audio::LoadSoundFromMemory(asset, *bytes.bytes);
				if (loaded.Ok()) return &sounds.emplace(asset, std::move(loaded.sound)).first->second;
				error = loaded.error;
			}
			core::LogError("[LUA ERROR] Audio: " + asset + ": " + error);
			failed.insert(asset);
			return nullptr;
		}

	public:
		explicit DeviceScriptAudio(audio::AudioDevice& audioDevice) : device(&audioDevice) {}

		[[nodiscard]] bool IsAvailable() const override { return device->IsAvailable(); }
		audio::VoiceHandle Play(const std::string& asset, const audio::PlayOptions& options) override
		{
			const audio::Sound* sound = Find(asset);
			return sound != nullptr ? device->Play(*sound, options) : audio::VoiceHandle{};
		}
		void StopVoice(audio::VoiceHandle handle, float fadeSeconds) override { device->StopVoice(handle, fadeSeconds); }
		void FadeVoice(audio::VoiceHandle handle, float level, float seconds) override
		{
			device->FadeVoice(handle, level, seconds);
		}
		[[nodiscard]] bool IsVoicePlaying(audio::VoiceHandle handle) const override
		{
			return device->IsVoicePlaying(handle);
		}
		bool PlayMusic(const std::string& asset, float fadeSeconds, std::string& error) override
		{
			return device->PlayMusic(asset, fadeSeconds, error);
		}
		void StopMusic(float fadeSeconds) override { device->StopMusic(fadeSeconds); }
		[[nodiscard]] bool IsMusicPlaying() const override { return device->IsMusicPlaying(); }
		void SetBusVolume(audio::Bus bus, float volume) override { device->SetBusVolume(bus, volume); }
		[[nodiscard]] float BusVolume(audio::Bus bus) const override { return device->BusVolume(bus); }
		void FadeBusVolume(audio::Bus bus, float volume, float seconds) override
		{
			device->FadeBusVolume(bus, volume, seconds);
		}
		void SetMasterVolume(float volume) override { device->SetMasterVolume(volume); }
		[[nodiscard]] float MasterVolume() const override { return device->MasterVolume(); }
	};
} // namespace engine::scripting
