#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "audio/audiodevice.hpp"
#include "core/assetsource.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "memorysource.hpp"
#include "scripting/devicescriptaudio.hpp"
#include "scripting/scriptaudio.hpp"
#include "scripting/scriptmanager.hpp"

using namespace engine;

namespace
{
	// Chosen before main, so SDL has not looked for an audio driver yet. The dummy driver plays nothing, so the
	// machine needs no sound card (and the sanitizer job never probes ALSA).
	[[maybe_unused]] const bool kDummyAudioChosen = []
	{
#ifdef _WIN32
		_putenv_s("SDL_AUDIO_DRIVER", "dummy");
#else
		setenv("SDL_AUDIO_DRIVER", "dummy", 1);
#endif
		return true;
	}();
} // namespace

namespace
{
	// Records what scripts ask for, so the bindings can be checked without a sound device.
	class RecordingAudio final : public scripting::ScriptAudio
	{
	public:
		struct Played
		{
			std::string asset;
			audio::PlayOptions options;
		};
		std::vector<Played> played;
		std::vector<std::string> calls;
		bool available = true;
		bool musicPlaying = false;
		std::uint64_t nextSerial = 1;
		std::map<audio::Bus, float> volumes;
		float master = 1.0f;

		[[nodiscard]] bool IsAvailable() const override { return available; }
		audio::VoiceHandle Play(const std::string& asset, const audio::PlayOptions& options) override
		{
			played.push_back({asset, options});
			if (asset == "missing.wav") return {};
			return {.index = 0, .serial = nextSerial++};
		}
		void StopVoice(audio::VoiceHandle handle, float fade) override
		{
			calls.push_back("stop " + std::to_string(handle.serial) + " " + std::to_string(fade));
		}
		void FadeVoice(audio::VoiceHandle handle, float level, float seconds) override
		{
			calls.push_back("fade " + std::to_string(handle.serial) + " " + std::to_string(level) + " " +
			                std::to_string(seconds));
		}
		[[nodiscard]] bool IsVoicePlaying(audio::VoiceHandle handle) const override { return handle.serial == 1; }
		bool PlayMusic(const std::string& asset, float fade, std::string& error) override
		{
			if (asset == "bad.ogg")
			{
				error = "no such file";
				return false;
			}
			calls.push_back("music " + asset + " " + std::to_string(fade));
			musicPlaying = true;
			return true;
		}
		void StopMusic(float fade) override
		{
			calls.push_back("stopmusic " + std::to_string(fade));
			musicPlaying = false;
		}
		[[nodiscard]] bool IsMusicPlaying() const override { return musicPlaying; }
		void SetBusVolume(audio::Bus bus, float volume) override { volumes[bus] = volume; }
		[[nodiscard]] float BusVolume(audio::Bus bus) const override
		{
			const auto found = volumes.find(bus);
			return found == volumes.end() ? 1.0f : found->second;
		}
		void FadeBusVolume(audio::Bus bus, float volume, float seconds) override
		{
			calls.push_back("busfade " + std::to_string(static_cast<int>(bus)) + " " + std::to_string(volume) + " " +
			                std::to_string(seconds));
		}
		void SetMasterVolume(float volume) override { master = volume; }
		[[nodiscard]] float MasterVolume() const override { return master; }
	};

	struct AudioRig
	{
		test::MemorySource source;
		core::ScopedAssetSource scoped{source};
		ecs::World world;
		ecs::Scheduler scheduler;
		RecordingAudio audio;

		AudioRig()
		{
			scripting::AddScripting(world, scheduler);
			world.resources.Get<scripting::ScriptManager>().SetAudio(&audio);
		}

		[[nodiscard]] scripting::ScriptManager& Manager() { return world.resources.Get<scripting::ScriptManager>(); }
		bool Run(const char* code) { return Manager().State().ExecuteString(code); }
		[[nodiscard]] sol::state& Lua() { return Manager().State().Lua(); }
	};
} // namespace

TEST_CASE("Audio.Play passes the options to the backend and returns a voice", "[scripting][audio]")
{
	AudioRig rig;
	CHECK(rig.Run(R"(
		available = Audio.IsAvailable()
		v = Audio.Play("jump.wav", { bus = "Ui", volume = 0.5, pitchVariance = 0.1, priority = 3,
			maxInstances = 2, cooldown = 0.25, loop = true, limitKey = 7 })
		plain = Audio.Play("coin.wav")
		playing = v:IsPlaying()
		other = plain:IsPlaying()
		v:Fade(0.2, 1.5)
		v:Stop(0.5)
	)"));
	CHECK(rig.Lua()["available"].get<bool>());
	REQUIRE(rig.audio.played.size() == 2);
	const audio::PlayOptions& options = rig.audio.played[0].options;
	CHECK(rig.audio.played[0].asset == "jump.wav");
	CHECK(options.bus == audio::Bus::Ui);
	CHECK(options.volume == 0.5f);
	CHECK(options.pitchVariance == 0.1f);
	CHECK(options.priority == 3);
	CHECK(options.maxInstances == 2);
	CHECK(options.cooldownSeconds == 0.25f);
	CHECK(options.loop);
	CHECK(options.limitKey == 7);
	const audio::PlayOptions& defaults = rig.audio.played[1].options;
	CHECK(defaults.bus == audio::Bus::Sfx);
	CHECK(defaults.volume == 1.0f);
	CHECK_FALSE(defaults.loop);
	CHECK(rig.Lua()["playing"].get<bool>());
	CHECK_FALSE(rig.Lua()["other"].get<bool>());
	REQUIRE(rig.audio.calls.size() == 2);
	CHECK(rig.audio.calls[0].starts_with("fade 1 0.2"));
	CHECK(rig.audio.calls[1].starts_with("stop 1 0.5"));
}

TEST_CASE("Audio.Play returns nil when nothing started or the options are wrong", "[scripting][audio]")
{
	AudioRig rig;
	CHECK(rig.Run(R"(
		missing = Audio.Play("missing.wav")
		badBus = Audio.Play("a.wav", { bus = "Loud" })
		numberBus = Audio.Play("a.wav", { bus = 3 })
		junk = Audio.Play("a.wav", { volume = "loud", priority = 1/0, maxInstances = 0/0 })
	)"));
	CHECK(rig.Lua().get<sol::object>("missing").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua().get<sol::object>("badBus").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua().get<sol::object>("numberBus").get_type() == sol::type::lua_nil);
	CHECK(rig.Lua().get<sol::object>("junk").get_type() != sol::type::lua_nil); // bad values fall back to defaults
	REQUIRE(rig.audio.played.size() == 2);                                      // the bad-bus calls never reached it
	CHECK(rig.audio.played[1].options.volume == 1.0f);
	CHECK(rig.audio.played[1].options.priority == 0);
}

TEST_CASE("Audio music and mixer calls reach the backend", "[scripting][audio]")
{
	AudioRig rig;
	CHECK(rig.Run(R"(
		ok = Audio.PlayMusic("theme.ogg", 1.5)
		bad = Audio.PlayMusic("bad.ogg")
		playing = Audio.IsMusicPlaying()
		Audio.StopMusic(2)
		after = Audio.IsMusicPlaying()
		setOk = Audio.SetBusVolume("Music", 0.4)
		unknown = Audio.SetBusVolume("Nope", 1)
		vol = Audio.BusVolume("Music")
		sfx = Audio.BusVolume("Sfx")
		fadeOk = Audio.FadeBusVolume("Voice", 0, 3)
		Audio.SetMasterVolume(0.8)
		master = Audio.MasterVolume()
	)"));
	CHECK(rig.Lua()["ok"].get<bool>());
	CHECK_FALSE(rig.Lua()["bad"].get<bool>());
	CHECK(rig.Lua()["playing"].get<bool>());
	CHECK_FALSE(rig.Lua()["after"].get<bool>());
	CHECK(rig.Lua()["setOk"].get<bool>());
	CHECK_FALSE(rig.Lua()["unknown"].get<bool>());
	CHECK(rig.Lua()["vol"].get<float>() == 0.4f);
	CHECK(rig.Lua()["sfx"].get<float>() == 1.0f);
	CHECK(rig.Lua()["fadeOk"].get<bool>());
	CHECK(rig.Lua()["master"].get<float>() == 0.8f);
	REQUIRE(rig.audio.calls.size() == 3);
	CHECK(rig.audio.calls[0].starts_with("music theme.ogg 1.5"));
	CHECK(rig.audio.calls[1].starts_with("stopmusic 2"));
	CHECK(rig.audio.calls[2].starts_with("busfade 4 0.0"));
}

TEST_CASE("Without a backend the Audio calls are harmless no-ops", "[scripting][audio]")
{
	AudioRig rig;
	rig.Manager().SetAudio(nullptr);
	CHECK(rig.Run(R"(
		available = Audio.IsAvailable()
		v = Audio.Play("a.wav")
		music = Audio.PlayMusic("m.ogg")
		Audio.StopMusic()
		Audio.SetMasterVolume(1)
		vol = Audio.BusVolume("Sfx")
		setOk = Audio.SetBusVolume("Sfx", 1)
	)"));
	CHECK_FALSE(rig.Lua()["available"].get<bool>());
	CHECK(rig.Lua().get<sol::object>("v").get_type() == sol::type::lua_nil);
	CHECK_FALSE(rig.Lua()["music"].get<bool>());
	CHECK_FALSE(rig.Lua()["setOk"].get<bool>());
	CHECK(rig.Lua()["vol"].get<float>() == 0.0f);
	rig.audio.available = false; // a backend with no device reports it
	rig.Manager().SetAudio(&rig.audio);
	CHECK(rig.Run("available = Audio.IsAvailable()"));
	CHECK_FALSE(rig.Lua()["available"].get<bool>());
}

TEST_CASE("Scripts can play sounds from their callbacks", "[scripting][audio]")
{
	AudioRig rig;
	rig.source.Put("s.lua", R"(
		local S = {}
		function S:OnFixedUpdate() Audio.Play("tick.wav") end
		return S
	)");
	const ecs::Entity entity = rig.world.registry.Create();
	rig.world.registry.Add<scripting::ScriptComponent>(entity, "s.lua");
	ecs::FrameContext context;
	context.dt = 0.5;
	rig.scheduler.Run(ecs::Phase::Update, rig.world, context);
	rig.scheduler.Run(ecs::Phase::Update, rig.world, context);
	CHECK(rig.audio.played.size() == 2);
}

TEST_CASE("DeviceScriptAudio reports a missing sound once and plays nothing without a device", "[scripting][audio]")
{
	test::MemorySource source;
	core::ScopedAssetSource scoped{source};
	audio::AudioDevice device; // may have no output in a test environment: Play then returns no handle either way
	scripting::DeviceScriptAudio bridge{device};
	CHECK_FALSE(bridge.Play("nope.wav", {}));
	CHECK_FALSE(bridge.Play("nope.wav", {})); // not read a second time
	CHECK(source.Reads("nope.wav") == 1);
	source.Put("junk.wav", "this is not a wav file");
	CHECK_FALSE(bridge.Play("junk.wav", {}));
	CHECK(bridge.BusVolume(audio::Bus::Music) == 1.0f);
	bridge.SetBusVolume(audio::Bus::Music, 0.5f);
	CHECK(bridge.BusVolume(audio::Bus::Music) == 0.5f);
	CHECK(bridge.IsAvailable() == device.IsAvailable());
}
