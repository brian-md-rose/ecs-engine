# Time control (time scale and pause)

The fixed timestep lives inside `Application`, so a game cannot call `SetTimeScale` or `SetPaused` on it directly. A game asks through two resources, the same way it asks for a display change or a screenshot.

```cpp
#include "core/timecontrol.hpp"

world.resources.Emplace<engine::core::TimeRequest>();
world.resources.Emplace<engine::core::TimeInfo>();   // optional, to read back
```

`ScheduledGame` hands both out through `Game::Time()` when the world has them (a game that derives from `Game` directly overrides `Time()` and returns a `TimeLink`).

## Asking

```cpp
auto& request = world.resources.Get<engine::core::TimeRequest>();
request.timeScale = 4.0;  // 1 is normal, 0.5 slow motion, 4 fast forward
request.paused = true;    // no update runs; the picture stays where it was
```

An unset field leaves that setting alone. `Application` applies the request before the next frame's updates and clears it, so a request made inside `Update` takes effect from the next frame (the updates still left in this frame run). A time scale below 0, or not a number, is treated as 0. A scale of 0 stops the updates but `paused` stays false, so use `paused` to pause.

## Reading

`TimeInfo` is refreshed after each frame's updates:

| Field | Meaning |
| --- | --- |
| `timeScale`, `paused` | what is in force |
| `updatesThisFrame` | fixed updates the last frame ran (0 while paused) |
| `updatesTotal`, `framesTotal` | counts since `Run` began |
| `stallCapHits` | frames where the `maxUpdatesPerFrame` cap dropped time |

## Notes

- Real time that passes during a pause is dropped, not replayed on resume (`FixedTimestep::SetPaused`).
- At a time scale above 1 the cap `ApplicationConfig::maxUpdatesPerFrame` still applies, so a slow frame cannot spiral; `stallCapHits` shows how often it fired.
- Under the editor, Play uses the editor's own Pause, Step and Speed controls, and a game's `TimeRequest` is not applied there. With the devui overlay (`TimedGame`) the request is passed through.
- Slowing only some things (bullet time) is still a game-side time-scale resource read by its systems. This is the global control underneath it.
