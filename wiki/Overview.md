# Overview

ecs-engine is a 2D game engine written to learn how engines work. It is engine-first: each roadmap phase added a reusable system, and the game stays a thin layer on top. It is also the base for Brian's later games, which use tagged engine releases.

## What is in it

| Area | Highlights |
|---|---|
| ECS | generational `Entity` handles, sparse-set `ComponentPool`s, `Registry::Each` with `Without` filters, `OnAdd`/`OnRemove` hooks, `CommandBuffer` |
| Game flow | phased `Scheduler` with run conditions, `State<T>`/`NextState<T>`, a typed event bus, typed `Resources` |
| Scenes | a type registry plus JSON scenes, ids remapped on load |
| Graphics | batched 2D renderer, sprites, bitmap-font text (UTF-8), camera zoom/shake/follow, screen fades, tile maps |
| Input | keyboard, mouse, text input, up to four gamepads |
| Audio | synthesised effects, `.wav` and `.ogg` files, three mixer buses, crossfading music |
| UI | buttons, nine-slice panels, scrolling lists, focus navigation, dialogue and choice menus |
| Data | JSON reader/writer, save data, seeded PCG32 `Random`, levelled log |
| Editor | optional Dear ImGui editor with Play/Stop, Viewport, undo, prefabs, asset browser, profiler, build settings |
| Debug | F3 panel with FPS, draw time and per-system timings |

Warnings are errors on every compiler (`/Wall /WX /analyze`, `-Wshadow -Wconversion` and more). Gameplay logic is SDL-free, so it is unit-tested on CI.

## Status

Every roadmap phase is done. See the [roadmap](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/ROADMAP.md) and the [changelog](https://github.com/brian-md-rose/ecs-engine/blob/main/CHANGELOG.md).

## License

MIT.
