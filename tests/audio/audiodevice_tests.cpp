#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#include "audio/audiodevice.hpp"
#include "audio/sound.hpp"
#include "audio/soundfile.hpp"

// The device's own tests need SDL, so they are platform tests. They run on SDL's dummy audio driver, which takes the
// samples and plays nothing, so the machine needs no sound card. What is heard is checked by ear (see docs/audio.md);
// the choices the mixer makes are tested without SDL in mixing_tests.cpp.
namespace
{
	using engine::audio::AudioDevice;
	using engine::audio::Bus;

	const std::filesystem::path kData{ENGINE_TEST_DATA_DIR};

	// Chosen before main, so SDL has not looked for an audio driver yet.
	[[maybe_unused]] const bool kDummyAudioChosen = []
	{
#ifdef _WIN32
		_putenv_s("SDL_AUDIO_DRIVER", "dummy");
#else
		setenv("SDL_AUDIO_DRIVER", "dummy", 1);
#endif
		return true;
	}();

	void Wait(int milliseconds)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
	}
} // namespace

TEST_CASE("The device plays sounds of any format and takes volume and priority", "[audio][device]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const auto wav = engine::audio::LoadSound(kData / "audio" / "tone_stereo_22050.wav");
	const auto ogg = engine::audio::LoadSound(kData / "audio" / "tone_mono_44100.ogg");
	REQUIRE(wav.Ok());
	REQUIRE(ogg.Ok());

	// More sounds than voices, on every bus, at different priorities: it must neither crash nor block.
	for (int i = 0; i < 100; ++i)
	{
		audio.Play(wav.sound, {.bus = Bus::Ui, .volume = 0.5f, .priority = i % 3});
		audio.Play(ogg.sound, {.bus = Bus::Sfx, .pitchVariance = 0.2f, .priority = i % 5});
		audio.Play(ogg.sound, {.bus = Bus::Music, .volume = 2.0f}); // out of range is clamped
	}
	audio.Play({}); // an empty Sound is nothing to play

	audio.SetBusVolume(Bus::Sfx, 0.25f);
	CHECK(audio.BusVolume(Bus::Sfx) == 0.25f);
	audio.SetBusVolume(Bus::Ui, -3.0f);
	CHECK(audio.BusVolume(Bus::Ui) == 0.0f);
	audio.SetMasterVolume(0.5f);
	CHECK(audio.MasterVolume() == 0.5f);
}

TEST_CASE("Music starts, crossfades to another track, stops, and a bad file leaves it alone", "[audio][device][music]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::filesystem::path first = kData / "audio" / "tone_mono_44100.ogg";
	const std::filesystem::path second = std::filesystem::temp_directory_path() / "engine_audiodevice_test_second.ogg";
	std::filesystem::copy_file(first, second, std::filesystem::copy_options::overwrite_existing);

	std::string error;
	CHECK_FALSE(audio.IsMusicPlaying());
	REQUIRE(audio.PlayMusic(first, 0.05f, error));
	CHECK(error.empty());
	CHECK(audio.IsMusicPlaying());
	CHECK(audio.PlayMusic(first, 0.05f, error)); // already playing: nothing to do

	Wait(30); // let the audio thread decode some

	REQUIRE(audio.PlayMusic(second, 0.05f, error)); // the crossfade
	Wait(100);

	CHECK_FALSE(audio.PlayMusic(kData / "audio" / "missing.ogg", 0.05f, error));
	CHECK_FALSE(error.empty());
	CHECK(audio.IsMusicPlaying()); // the track that was playing carries on

	audio.SetBusVolume(Bus::Music, 0.3f);
	audio.StopMusic(0.05f);
	CHECK_FALSE(audio.IsMusicPlaying());
	Wait(100);
	audio.StopMusic(0.0f); // nothing playing: harmless

	// The tracks that faded out are still held until Update lets them go.
	audio.Update();
	CHECK(audio.FadingTrackCount() == 0);

	std::error_code ec;
	std::filesystem::remove(second, ec);
}

TEST_CASE("Tracks that have faded out are released by Update, and fades requested in a hurry end where the last asked",
          "[audio][device][music]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::filesystem::path first = kData / "audio" / "tone_mono_44100.ogg";
	const std::filesystem::path second = std::filesystem::temp_directory_path() / "engine_audiodevice_test_fast.ogg";
	std::filesystem::copy_file(first, second, std::filesystem::copy_options::overwrite_existing);

	// Crossfades back and forth faster than the audio thread can follow each: every request is read whole.
	std::string error;
	for (int i = 0; i < 40; ++i)
	{
		REQUIRE(audio.PlayMusic(i % 2 == 0 ? first : second, 0.01f, error));
	}
	CHECK(audio.IsMusicPlaying());
	CHECK(audio.FadingTrackCount() > 0);

	Wait(200); // long enough for every fade-out to finish, and the loop to wrap round the short file a few times
	audio.Update();
	CHECK(audio.FadingTrackCount() == 0);
	CHECK(audio.IsMusicPlaying()); // the last one is still going, and never ran dry

	audio.StopMusic(0.02f);
	Wait(150);
	audio.Update();
	CHECK(audio.FadingTrackCount() == 0);
	CHECK_FALSE(audio.IsMusicPlaying());

	std::error_code ec;
	std::filesystem::remove(second, ec);
}

TEST_CASE("Music is ducked while a jingle plays", "[audio][device][duck]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 2.0f}}};
	const auto jingle = engine::audio::Synthesize(tones);
	REQUIRE_FALSE(jingle.samples.empty());

	audio.SetDuck({.level = 0.25f, .attackSeconds = 0.0f, .releaseSeconds = 0.0f});
	CHECK(audio.Duck().level == 0.25f);
	CHECK(audio.DuckGain() == 1.0f);
	audio.Update();
	CHECK(audio.DuckGain() == 1.0f); // nothing playing

	audio.Play(jingle, {.bus = Bus::Sfx});
	audio.Update();
	CHECK(audio.DuckGain() == 1.0f); // an effect does not duck the music

	audio.Play(jingle, {.bus = Bus::Jingle});
	audio.Update();
	CHECK(audio.DuckGain() == 0.25f);

	audio.SetBusVolume(Bus::Jingle, 0.5f);
	CHECK(audio.BusVolume(Bus::Jingle) == 0.5f);
}

TEST_CASE("The duck is released once the jingle has finished", "[audio][device][duck]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 0.1f}}};
	const auto jingle = engine::audio::Synthesize(tones);
	audio.SetDuck({.level = 0.25f, .attackSeconds = 0.0f, .releaseSeconds = 0.0f});
	audio.Update(); // the first call has no earlier one to measure from
	audio.Play(jingle, {.bus = Bus::Jingle});
	audio.Update();
	CHECK(audio.DuckGain() == 0.25f);

	// The dummy driver takes the samples in real time; give it a few seconds at most to finish a tenth of one.
	for (int i = 0; i < 60 && audio.DuckGain() < 1.0f; ++i)
	{
		Wait(50);
		audio.Update();
	}
	CHECK(audio.DuckGain() == 1.0f);
}

TEST_CASE("A gradual duck moves a little each update and never past its level", "[audio][device][duck]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 5.0f}}};
	const auto jingle = engine::audio::Synthesize(tones);
	audio.SetDuck({.level = 0.5f, .attackSeconds = 0.2f, .releaseSeconds = 0.2f});
	audio.Update();
	audio.Play(jingle, {.bus = Bus::Jingle});
	Wait(60);
	audio.Update();
	CHECK(audio.DuckGain() < 1.0f);
	for (int i = 0; i < 20 && audio.DuckGain() > 0.5f; ++i)
	{
		Wait(50);
		audio.Update();
	}
	CHECK(audio.DuckGain() == 0.5f);
}

TEST_CASE("Bus volumes fade over time, the Voice bus has its own, and a set cancels a fade", "[audio][device][fade]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	audio.SetBusVolume(Bus::Voice, 0.8f);
	CHECK(audio.BusVolume(Bus::Voice) == 0.8f);
	CHECK(audio.BusVolume(Bus::Sfx) == 1.0f); // the others are untouched

	audio.FadeBusVolume(Bus::Sfx, 0.0f, 0.2f);
	CHECK(audio.IsBusFading(Bus::Sfx));
	CHECK(audio.BusVolume(Bus::Sfx) == 1.0f); // nothing moves until Update
	audio.Update();                           // the first call only starts the clock
	Wait(50);
	audio.Update();
	CHECK(audio.BusVolume(Bus::Sfx) < 1.0f);
	CHECK(audio.BusVolume(Bus::Sfx) > 0.0f);
	Wait(300);
	audio.Update();
	CHECK(audio.BusVolume(Bus::Sfx) == 0.0f);
	CHECK_FALSE(audio.IsBusFading(Bus::Sfx));

	audio.FadeBusVolume(Bus::Sfx, 1.0f, 10.0f);
	CHECK(audio.IsBusFading(Bus::Sfx));
	audio.SetBusVolume(Bus::Sfx, 0.5f);
	CHECK_FALSE(audio.IsBusFading(Bus::Sfx));
	CHECK(audio.BusVolume(Bus::Sfx) == 0.5f);

	audio.FadeBusVolume(Bus::Sfx, 0.25f, 0.0f); // no time is a plain set
	CHECK(audio.BusVolume(Bus::Sfx) == 0.25f);
	CHECK_FALSE(audio.IsBusFading(Bus::Sfx));
}

TEST_CASE("A sound's instance limit and cooldown refuse the extra plays and count them", "[audio][device][limit]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");
	const auto ogg = engine::audio::LoadSound(kData / "audio" / "tone_mono_44100.ogg");
	REQUIRE(ogg.Ok());

	audio.ResetCounters();
	for (int i = 0; i < 5; ++i)
		audio.Play(ogg.sound, {.maxInstances = 2});
	CHECK(audio.Counters().played == 2);
	CHECK(audio.Counters().limited == 3);
	CHECK(audio.Counters().dropped == 0);

	audio.ResetCounters();
	const engine::audio::PlayOptions limited{.cooldownSeconds = 5.0f, .limitKey = 42};
	audio.Play(ogg.sound, limited);
	audio.Play(ogg.sound, limited);
	CHECK(audio.Counters().played == 1);
	CHECK(audio.Counters().limited == 1);
	audio.Play(ogg.sound, {.cooldownSeconds = 5.0f, .limitKey = 43}); // another key is its own sound
	CHECK(audio.Counters().played == 2);
	audio.Play(ogg.sound); // no limit set
	audio.Play(ogg.sound);
	CHECK(audio.Counters().played == 4);
}

TEST_CASE("A looping sound keeps playing until it is stopped, and its handle goes stale afterwards",
          "[audio][device][loop]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");
	const auto wav = engine::audio::LoadSound(kData / "audio" / "tone_stereo_22050.wav");
	REQUIRE(wav.Ok());

	const auto once = audio.Play(wav.sound, {.bus = Bus::Sfx});
	CHECK(once);
	const auto handle = audio.Play(wav.sound, {.bus = Bus::Sfx, .priority = 5, .loop = true});
	REQUIRE(handle);
	CHECK(handle.serial != once.serial);
	CHECK(audio.IsVoicePlaying(handle));

	// Several times the length of the sound later, with Update called as a game does, it is still going.
	for (int i = 0; i < 20; ++i)
	{
		Wait(20);
		audio.Update();
	}
	CHECK(audio.IsVoicePlaying(handle));

	// A fade down and back up does not stop it.
	audio.FadeVoice(handle, 0.0f, 0.02f);
	Wait(60);
	audio.Update();
	CHECK(audio.IsVoicePlaying(handle));
	audio.FadeVoice(handle, 1.0f, 0.0f);

	// A stop with a fade ends once the fade has run.
	audio.StopVoice(handle, 0.05f);
	CHECK(audio.IsVoicePlaying(handle)); // still fading out
	for (int i = 0; i < 50 && audio.IsVoicePlaying(handle); ++i)
	{
		Wait(10);
		audio.Update();
	}
	CHECK_FALSE(audio.IsVoicePlaying(handle));

	// Stopping at once, and calls on a handle that has ended or was never given, are harmless.
	const auto second = audio.Play(wav.sound, {.priority = 5, .loop = true});
	REQUIRE(second);
	audio.StopVoice(second);
	CHECK_FALSE(audio.IsVoicePlaying(second));
	audio.StopVoice(second, 1.0f);
	audio.FadeVoice(second, 0.5f, 1.0f);
	audio.StopVoice({});
	CHECK_FALSE(audio.IsVoicePlaying({}));
}

TEST_CASE("A sound that is refused gives an empty handle", "[audio][device][loop]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");
	CHECK_FALSE(audio.Play({}));
	const auto wav = engine::audio::LoadSound(kData / "audio" / "tone_stereo_22050.wav");
	REQUIRE(wav.Ok());
	CHECK(audio.Play(wav.sound, {.cooldownSeconds = 5.0f, .limitKey = 77}));
	CHECK_FALSE(audio.Play(wav.sound, {.cooldownSeconds = 5.0f, .limitKey = 77}));
}

TEST_CASE("Music plays from a WAV file, and an unsupported format is a clear error", "[audio][device][music]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");
	std::string error;
	REQUIRE(audio.PlayMusic(kData / "audio" / "tone_stereo_22050.wav", 0.02f, error));
	CHECK(error.empty());
	CHECK(audio.IsMusicPlaying());
	Wait(300); // several times the length of the 0.1 s file: it loops
	audio.Update();
	CHECK(audio.IsMusicPlaying());

	// A crossfade from the WAV to an Ogg and back.
	REQUIRE(audio.PlayMusic(kData / "audio" / "tone_mono_44100.ogg", 0.02f, error));
	REQUIRE(audio.PlayMusic(kData / "audio" / "tone_stereo_22050.wav", 0.02f, error));

	// The extension decides; anything else says what is allowed, and the music carries on.
	CHECK_FALSE(audio.PlayMusic(kData / "audio" / "song.mp3", 0.02f, error));
	CHECK(error.find("unsupported music format \".mp3\"") != std::string::npos);
	CHECK(error.find(".ogg or .wav") != std::string::npos);
	CHECK_FALSE(audio.PlayMusic(kData / "audio" / "song", 0.02f, error));
	CHECK(error.find("no file extension") != std::string::npos);
	CHECK(audio.IsMusicPlaying());

	// A file that is not what its extension says is a read error, not a crash.
	CHECK_FALSE(audio.PlayMusic(kData / "audio" / "tone_mono_44100.ogg.missing.wav", 0.02f, error));
	CHECK_FALSE(error.empty());
	audio.StopMusic(0.0f);
}

TEST_CASE("A very short loop is still topped up", "[audio][device][loop]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");
	engine::audio::Sound blip;
	blip.samples.assign(441, 0.1f); // 10 ms
	const auto handle = audio.Play(blip, {.priority = 5, .loop = true});
	REQUIRE(handle);
	for (int i = 0; i < 10; ++i)
	{
		Wait(30);
		audio.Update();
	}
	CHECK(audio.IsVoicePlaying(handle));
	audio.StopVoice(handle);
	CHECK_FALSE(audio.IsVoicePlaying(handle));
}

// SDL resamples a sound that is pitched or not at the device's rate, and holds back its last few frames until it is
// told that no more follow. A voice that kept them would look busy for good.
TEST_CASE("A resampled sound that has ended is no longer playing", "[audio][device][resample]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 0.05f}}};
	const auto tone = engine::audio::Synthesize(tones);
	engine::audio::Sound otherRate = tone;
	otherRate.sampleRate = 22050;

	const auto pitched = audio.Play(tone, {.pitchVariance = 0.04f});
	const auto converted = audio.Play(otherRate);
	REQUIRE(pitched);
	REQUIRE(converted);
	CHECK(audio.IsVoicePlaying(pitched));
	CHECK(audio.IsVoicePlaying(converted));
	for (int i = 0; i < 150 && (audio.IsVoicePlaying(pitched) || audio.IsVoicePlaying(converted)); ++i)
		Wait(20);
	CHECK_FALSE(audio.IsVoicePlaying(pitched));
	CHECK_FALSE(audio.IsVoicePlaying(converted));
}

TEST_CASE("A pitched sound at its instance limit plays again once the earlier ones have ended",
          "[audio][device][limit][resample]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 0.2f}}};
	const auto swing = engine::audio::Synthesize(tones);
	const engine::audio::PlayOptions options{.pitchVariance = 0.04f, .maxInstances = 2};
	REQUIRE(audio.Play(swing, options));
	REQUIRE(audio.Play(swing, options));
	CHECK_FALSE(audio.Play(swing, options)); // the limit itself still holds

	// Enough plays that every one of the first voices must have been given back.
	for (int play = 0; play < 4; ++play)
	{
		engine::audio::VoiceHandle handle;
		for (int i = 0; i < 150 && !handle; ++i)
		{
			Wait(20);
			handle = audio.Play(swing, options);
		}
		REQUIRE(handle);
	}
}

TEST_CASE("The duck is released once a pitched jingle has finished", "[audio][device][duck][resample]")
{
	AudioDevice audio;
	if (!audio.IsAvailable()) SKIP("no audio device, not even the dummy driver");

	const std::array<engine::audio::Tone, 1> tones{{{.startHz = 440.0f, .endHz = 440.0f, .seconds = 0.1f}}};
	const auto jingle = engine::audio::Synthesize(tones);
	audio.SetDuck({.level = 0.25f, .attackSeconds = 0.0f, .releaseSeconds = 0.0f});
	audio.Update(); // the first call has no earlier one to measure from
	audio.Play(jingle, {.bus = Bus::Jingle, .pitchVariance = 0.04f});
	audio.Update();
	CHECK(audio.DuckGain() == 0.25f);
	for (int i = 0; i < 150 && audio.DuckGain() < 1.0f; ++i)
	{
		Wait(20);
		audio.Update();
	}
	CHECK(audio.DuckGain() == 1.0f);
}
