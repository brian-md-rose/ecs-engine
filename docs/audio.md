# Audio

`AudioDevice` (in `engine::platform`) owns SDL's audio subsystem and the default playback device. With no device (a CI
runner, a machine without sound) the reason is logged once and every call does nothing, so a game runs the same either way.
The decisions it makes live in `audio/mixing.hpp`, which has no SDL and is tested directly.

## Sounds

A `Sound` is float samples, interleaved by channel, with its own `sampleRate` and `channels`.

- `Synthesize(tones)` makes mono 44.1 kHz effects from tones, so a game can have original sounds with no files.
- `LoadSound(path)` (`audio/soundfile.hpp`) reads a `.wav` (through `SDL_LoadWAV`) or an `.ogg` (through the vendored
  stb_vorbis) and keeps the file's own rate and channel count. It returns a `SoundResult`: check `Ok()`, and `error` says
  what was wrong. A missing, empty, truncated or wrong file is an error, never a crash.

Nothing is resampled ahead of time. `AudioDevice::Play` gives the voice's stream the sound's format and SDL converts it to
the device's (a stereo device, so a stereo file keeps its sides and a mono sound plays on both).

## Buses and voices

```cpp
audio.Play(sound, {.bus = Bus::Ui, .volume = 0.8f, .pitchVariance = 0.05f, .priority = 2});
audio.SetBusVolume(Bus::Music, 0.5f);   // live: applied to what is already playing
audio.SetMasterVolume(0.8f);
```

- Five buses, `Music`, `Sfx`, `Ui`, `Jingle` and `Voice` (spoken lines; Provisional), each with a volume from 0 to 1, and a master volume over all of them. A voice's
  gain is its own volume times its bus's times the master (`VoiceGain`), set with `SDL_SetAudioStreamGain`. Volumes outside
  0 to 1, and NaN, are clamped.
- `pitchVariance` of 0.1 plays each sound at a random speed between 0.9 and 1.1 of normal (`SDL_SetAudioStreamFrequencyRatio`),
  so a repeated effect doesn't sound mechanical.
- There are 32 voices. A new sound takes a free voice. If there is none it replaces the oldest of the voices with the lowest
  priority, unless every voice has a higher priority than the new sound, in which case the new sound is dropped
  (`ChooseVoice`).

## Jingles and ducking

```cpp
audio.SetDuck({.level = 0.3f, .attackSeconds = 0.08f, .releaseSeconds = 0.8f});   // optional: these are the defaults
audio.Play(levelUp, {.bus = Bus::Jingle});   // the music drops to 30% while it plays, then swells back
```

`Bus::Jingle` is for short fanfares (a level-up, an item pickup). While any sound on it is playing, the music
is scaled down to `level` over `attackSeconds`, and back up over `releaseSeconds` once the jingle is over (`StepDuck`,
straight lines, never overshooting). A time of 0 is instant. The Jingle bus has its own volume slider
(`SetBusVolume(Bus::Jingle, ...)`), and the Music bus and master volumes still apply on top of the duck. The ducking moves
forward in `audio.Update()`, so call it once a frame as you already do for music; `DuckGain()` says where it is.

## Volume fades and per-sound limits (Provisional)

New after v0.20; they may change in a minor release.

```cpp
audio.FadeBusVolume(Bus::Sfx, 0.0f, 1.5f);     // fade the effects out over 1.5 s (pause menu, a cutscene)
audio.FadeBusVolume(Bus::Voice, 1.0f, 0.3f);   // and the voice bus back up
audio.IsBusFading(Bus::Sfx);

audio.Play(footstep, {.maxInstances = 3, .cooldownSeconds = 0.05f});   // never more than 3, never closer than 50 ms
audio.Play(line, {.bus = Bus::Voice, .maxInstances = 1});              // one spoken line at a time
audio.Counters().limited;                                              // how many plays the limits refused
```

- `FadeBusVolume(bus, volume, seconds)` moves a bus to `volume` in a straight line over `seconds` from where it is now
  (`StepToward`). It moves forward in `audio.Update()`, like ducking and music, so call that once a frame. 0 seconds sets
  it at once, and `SetBusVolume` on the same bus cancels a fade under way. Music fades with the Music bus too, so
  `FadeBusVolume(Bus::Music, ...)` fades the music without stopping it (use `StopMusic(seconds)` to stop it).
- `maxInstances` stops a sound from stacking: while that many copies of it are still playing, another is refused. 0 is no
  limit. `cooldownSeconds` refuses a new one sooner than that after the last one *started* (it holds after the sound has
  ended, too). A refused play is not a dropped one: it is counted in `Counters().limited`, not `dropped`, and takes no voice.
- A sound is told apart by `limitKey`. The default (0) is the address of the `Sound`'s sample data, so one `Sound` object is one
  sound. Give your own key to share one limit across several variants (three footstep `Sound`s, one limit).
- The limits run before voices are chosen, so a sound that is refused never cuts off an older one. A cooldown is recorded
  when the play passes the limits, even if the sound is then dropped for lack of a voice.

## Looping sounds and voice handles (Provisional)

New after v0.21; they may change in a minor release.

```cpp
const auto hum = audio.Play(ambience, {.bus = Bus::Sfx, .priority = 5, .loop = true});   // repeats with no gap
audio.FadeVoice(hum, 0.4f, 1.0f);                  // the room gets noisier: its own level, over a second
audio.StopVoice(hum, 1.5f);                        // fade out and stop (0 stops at once)
audio.IsVoicePlaying(hum);
audio.Update();                                    // once a frame: tops the loop up and moves the fades along
```

- `Play` now returns a `VoiceHandle` (empty, and false, if nothing started: refused by a limit, dropped, or no device).
  Code that ignored the old `void` keeps working.
- A handle names one sound. Once that sound has ended, been stopped, or had its voice taken by another sound, the calls that
  take it do nothing and `IsVoicePlaying` is false, so a stale handle is safe to keep.
- A looping sound keeps its samples and the device keeps about 4 seconds of it queued, topped up in `Update()`. Without
  calls to `Update()` it plays out what was queued (a few seconds) and then stops, and a frame stalled for longer than that
  would leave a gap.
- A looping sound holds a voice until stopped. When every voice is busy, the oldest of the lowest priority is cut off
  first, so give ambience a priority above the short effects. A loop on `Bus::Jingle` ducks the music for as long as it
  plays.
- `FadeVoice` is a level on the voice itself, on top of its volume and its bus's. `StopVoice(handle, seconds)` fades to 0
  and then stops it; the fade runs in `Update()`.
- `maxInstances` counts loops too, so `.maxInstances = 1` makes sure a room's ambience is started once however often the
  room is entered; check `IsVoicePlaying` first if you need to know.

## Music

```cpp
std::string error;
audio.PlayMusic("music/level1.ogg", 1.5f, error);   // fades in over 1.5 seconds; any music playing fades out
audio.PlayMusic("music/boss.ogg", 1.5f, error);     // a crossfade
audio.StopMusic(2.0f);
audio.Update();                                      // once a frame: lets go of tracks that finished fading
```

Music is an `.ogg` (Ogg Vorbis) or a `.wav` file, chosen by the extension in any case; any other extension (`.mp3`, `.flac`) is refused with an error that names it and says `use .ogg or .wav`, so `PlayMusic` returns false and the old music carries on. A WAV is decoded once when it starts and played from memory (about 10 MB a minute at 44.1 kHz stereo, and it can't be a gap-free loop with padding any more than an Ogg can), so use Ogg for long tracks (Provisional). An Ogg track reads the compressed file into memory and decodes it a few thousand samples at a time
inside SDL's audio callback, on the audio thread, so a slow frame on the main thread can't starve it. At the end of the file
the decoder goes back to the start within the same buffer, so the loop has no gap (a file with encoder padding at its ends
can still have a tiny seam; trim it when exporting).

Each track fades sample by sample on the audio thread along equal-power curves (`EqualPowerFade`): the one going out follows
`cos` and the one coming in `sin`, so over a crossfade the loudness stays level and neither end clicks. `PlayMusic` of the
music already playing does nothing. A file that can't be played returns false with the reason, and the old music carries on.
The Music bus volume applies to all tracks, fading ones included.

## Checking by ear and by file

The tests cover the choices (`tests/audio/mixing_tests.cpp`), the loaders (`soundfile_tests.cpp`) and that the device takes
every call without crashing, on SDL's dummy audio driver (`audiodevice_tests.cpp`). To check what comes out, record the
mix: run a small program with `SDL_AUDIO_DRIVER=disk`, which writes the device's output to `sdlaudio.raw` (32-bit float,
stereo, 44.1 kHz), and look at it. A 1.5 s crossfade between a 440 Hz and an 880 Hz tone gave a constant RMS through the
fade, and the largest step between samples matched the sine's own slope, so no click.
