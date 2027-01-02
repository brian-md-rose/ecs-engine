# ecs-engine

[![CI](https://github.com/brian-md-rose/ecs-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/brian-md-rose/ecs-engine/actions/workflows/ci.yml)

A learning-focused 2D game engine built on a hand-written Entity Component System, and
**Tangle Run**, an original maze-chase game made with it: eat every pellet in the maze, dodge
four enemies with their own personalities, and grab power pellets to turn the tables. The
name, characters, mazes, art and sound are all original.

The work is **engine-first**: each phase added a reusable engine system, and the game stays a
thin layer on top. See [docs/ROADMAP.md](docs/ROADMAP.md) for the phases.

## Status

Every roadmap phase is done, up to **v0.26.0**; the roadmap's "Not started" list is extra features, not missing phases. The game is playable from title screen to game over,
with enemies, scoring, a HUD, sound effects and music, sprites, mouse, keyboard and gamepad menus, and
levels that get harder as you go. Phases 0 to 9 built the engine and the game; Phases 10 to 12 added the
general-purpose pieces a larger game needs: JSON and a seeded random number generator, mouse and text,
camera zoom and clipping, UI building blocks, display settings, gamepads, and audio files with a mixer and
music. Since then the engine has gained a type registry and JSON scenes, a Dear ImGui editor (hierarchy,
inspector, viewport and gizmos, prefabs, asset browser, tile-map and data-table tools, Play in editor),
tile maps and maps, collision and physics bodies, particles, camera effects and zones, an animator state
graph, localization, data tables, Lua scripting, and encrypted asset packs. See [docs/editor.md](docs/editor.md)
and the [changelog](CHANGELOG.md) for each release.

## Versions and releases

The engine uses [Semantic Versioning](https://semver.org/) and is released as `vX.Y.Z` git tags.
See [CHANGELOG.md](CHANGELOG.md) for what changed, and [docs/releasing.md](docs/releasing.md) for how
to pin a release from another project (`FetchContent` by tag) and how to cut one, and [docs/new-game.md](docs/new-game.md) for starting a new game on the engine, editor included.
The version is available in code as `<core/version.hpp>`. To use the engine from your own game:

```cmake
include(FetchContent)
FetchContent_Declare(ecs_engine
    GIT_REPOSITORY https://github.com/brian-md-rose/ecs-engine.git
    GIT_TAG        v0.26.0
    GIT_SUBMODULES thirdparty/SDL   # the engine builds its vendored SDL3
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(ecs_engine)

target_link_libraries(my_game PRIVATE engine::platform)   # or engine::core for a tool with no window or audio
```

## Features

**Engine** (`engine::core`, the SDL-free part, and `engine::platform`, which adds the SDL window, renderer and audio; both static libraries)

- **ECS**: `Entity` handles with generations, sparse-set `ComponentPool`s, a `Registry` whose
  `Each` loops over the smallest pool and can leave some out (`Each<Enemy>(Without<Frightened>, ...)`),
  hooks that run when a component is added or removed (`OnAdd<T>`, `OnRemove<T>`), and a
  `CommandBuffer` for creating and destroying entities safely during iteration. Debug builds
  assert on dead entities and missing components.
- **Parents and children**: an `ecs::Parent` link plus a `graphics::LocalTransform` places an
  entity relative to its parent, so a panel and its text move together; `DestroyWithChildren`
  removes a whole tree.
- **World and resources**: one-of-a-kind data (maze, score, game state) lives in typed
  `Resources` beside the registry ([ADR 0001](docs/decisions/0001-shared-game-data.md)).
- **Scheduler**: systems run in ordered phases (input, update, late update, render), each
  with an optional run condition.
- **States**: `State<T>` / `NextState<T>` with enter and exit systems, `InState` run conditions,
  `DespawnOnExit` / `DespawnOnEnter` for screen-scoped entities and sub-states, applied once per update before input
  ([ADR 0003](docs/decisions/0003-game-states.md)).
- **Events**: a typed event bus so scoring, audio and UI don't depend on each other
  ([ADR 0002](docs/decisions/0002-events.md)).
- **Scenes**: components described at run time by a type registry, and entities saved to and loaded from JSON with
  ids remapped on load, in `engine::core` with no editor needed ([scenes](docs/scenes.md),
  [ADR 0004](docs/decisions/0004-reflection-and-scenes.md)).
- **Editor** (optional, off by default; Windows is the supported platform, and CI also builds and tests it on Linux): a Dear ImGui editor behind `ENGINE_BUILD_EDITOR`: an overlay on a running game, or a standalone editor with scene files, Play and Stop, a viewport with picking and move, rotate and scale gizmos, a Game panel beside it, undo and redo, prefabs, asset browser, console, profiler, build settings, and Hierarchy and Inspector panels
  ([editor](docs/editor.md)).
- **Lua scripting** (off by default when the engine is used as a dependency; this repo's own build turns it on because it builds the sample game, whose rules and enemy AI are in Lua): `engine::scripting` embeds Lua 5.4 for trusted gameplay scripts, with entity-attached lifecycle callbacks and collision events, validated entity handles, input, time and logging, events and timers, spawning and component access, hierarchy, physics and collision queries, audio, camera, screen effects, particles, the animator, save flags, localization, tweens, scene changes and a seeded `Random` ([scripting](docs/scripting.md)).
- **Maps, grid and collision**: `maps/` loads and switches maps with spawn points and warps; `grid/` has grid movement
  (`GridActor` for what a scene saves, `GridMotion` for the moving part), pathfinding and wandering; `collision/`
  has colliders, a broad phase, tile shapes, a mover and physics bodies (`Velocity`, `RigidBody`)
  ([maps](docs/maps.md), [collision](docs/collision.md), [physics](docs/physics.md)).
- **Effects and animation**: particle emitters ([particles](docs/particles.md)), camera shake, dead zone, fades and
  room-based camera zones ([camera effects](docs/camera-effects.md)), additive blending for glows ([blending](docs/blending.md)), 2D lights and dark rooms ([lighting](docs/lighting.md)), an animator state graph
  ([animator](docs/animator.md)), and a sequencer with tweens and easing ([sequencer](docs/sequencer.md)).
- **Data and text**: data tables ([data tables](docs/data-tables.md)), localization with run-time language switching
  ([localization](docs/localization.md)), and dialogue ([dialogue](docs/dialogue.md)).
- **Asset packs**: the whole assets folder can ship as one tamper-checked, optionally encrypted `.pak`, built by the
  `engine_pack` tool or the editor's Build settings ([asset packs](docs/asset-packs.md)).
  See [Steam Deck and Linux](docs/steam-deck.md) for the Linux package and [web build](docs/web-build.md) for the
  browser (itch.io) build.
- **Platform**: an SDL3 window and an application loop with a fixed 60 Hz update and variable-rate
  rendering. SDL types stay out of the public headers.
- **Input**: one `Input` aggregate per update holding the keyboard (a full PC key set, plus the UTF-8 text typed
  for name fields), the mouse (position in logical pixels, wheel and three buttons, with edges) and up to four gamepads.
  `Input::lastUsed` says which device the player touched last.
  `ActionMap` maps what the player means to keys, pad buttons and sticks and supports rebinding
  ([input actions](docs/input-actions.md)).
- **Saves, state stack and time**: numbered, versioned save slots written so a crash cannot lose them
  ([saves](docs/saves.md)); states that can be pushed and popped so a menu sits over a live screen
  ([state stack](docs/state-stack.md)); and a time scale and pause a game asks for through resources
  ([time control](docs/time-control.md)).
- **Data and randomness**: a JSON reader and writer (`core/json.hpp`: ordered objects, line and column in parse
  errors), atomic file writes, save data, a levelled log file, and `Random`, a PCG32 generator that gives the same
  numbers on MSVC, GCC and Clang, with named streams and a saveable state.
- **Graphics**: shapes, animated sprites and bitmap-font text drawn in batches from one atlas
  texture, with a camera that scales a fixed logical resolution to the window and can zoom, shake and follow a point.
  A `ScreenSpace` tag makes an entity (and its children) ignore the camera, and a `ClipRect` confines one to a
  rectangle. Text wraps and aligns, and a character with no glyph draws as a placeholder. Sprites and the font are
  PNG files named by a small manifest, with the original text format as a fallback ([pixel sheets](docs/pixel-sheets.md)).
- **Tile maps**: `Tileset` and `TileLayer` hold a whole map layer in one array, with the tile size as data, per-tile flags (solid, water, one-way, your own) and drawing that emits only the visible cells ([tile maps](docs/tilemap.md)).
- **UI**: a mouse pointer, hit-testing with layers, buttons that report hover, press and click, nine-slice panels,
  clipped scrolling lists, Tab focus and wrapped text, all as plain components and systems with no look of their own
  ([UI guide](docs/ui.md)). Tangle Run's menus are built from these, and it also has a demo screen under OPTIONS.
- **Display**: windowed, borderless or exclusive fullscreen, VSync and frame cap, and integer or fit scaling, all changed
  while running through a resource ([display](docs/display.md)).
- **Gamepads**: up to four pads with hotplug, deadzones, button names by position and focus navigation in the UI
  ([gamepads](docs/gamepad.md)).
- **Audio**: an SDL3 audio device that plays synthesised sound effects and sound files (`.wav`, and `.ogg` through the vendored
  stb_vorbis), each at its own sample rate and channel count, mixed on named buses with live volumes and fades, plus looping sounds and looping music (`.ogg` streamed, or `.wav`) that
  crossfades ([audio](docs/audio.md)).
- **Debug panel** (F3): frames per second, draw time, entity counts per component and the
  time each system takes, drawn on screen with the bitmap font. The scheduler times every system.

**Game**

- Mazes as editor scenes ([format](docs/maze-format.md)) and grid movement with buffered turns,
  corner tolerance, wall stops and wrap tunnels, written as pure functions.
- Four enemies whose AI is a Lua script (`game/assets/scripts/ai.lua`): they steer toward a target tile, each choosing it differently, and switch
  between patrol, chase, frightened and returning home on a per-level schedule
  ([enemies](docs/enemies.md)).
- Pellets, power pellets, a cherry that appears on a free tile every few seconds, score, high score and lives, driven by engine states
  (screens: Title, Help, Options, NameEntry, Playing, LevelTransition, GameOver; the round and pause
  are sub-states of Playing; see [screens](docs/screens.md)).
- A difficulty curve read from `game/assets/levels.txt`, editable without rebuilding
  ([difficulty](docs/difficulty.md)).
- What a pellet, power pellet and cherry are worth is a data table, `game/assets/data/pickups.json`
  ([data tables](docs/data-tables.md)).
- Title screen, pause menu and HUD, with mouse-clickable buttons, and a scrolling how-to-play screen, all built from
  the engine's UI module. The menu screens are laid out by scene files in `game/assets/scenes/`, which open in the editor.
- Options screen (sound, music, volume, starting lives, display), saved with the high score. Looping music
  (`game/assets/music/theme.ogg`) on the mixer's music bus, effects on the effects bus.
- Arcade-style name entry for a new high score, shown on the title screen.
- A level-transition screen between levels.

Gameplay logic is SDL-free, so it is unit-tested on CI alongside the engine.

## Controls

| Keyboard          | Gamepad               | Action                                       |
|-------------------|-----------------------|----------------------------------------------|
| Arrow keys / WASD | D-pad or left stick   | Move; pick a menu item; change an option or a name letter (up/down), move between name slots or change an option (left/right) |
| Enter / Space     | South button (A, Cross) | Choose a menu item or change an option; confirm a name; leave GAME OVER |
| P / Esc           | Start or Back         | Pause; go back from the options and how-to-play screens |
| F1                |                       | Toggle the rendering stress test (in `tangle_run_editor --overlay`, the editor overlay instead) |
| F3                |                       | Toggle the debug panel                       |
| F9                |                       | Save a screenshot ([docs/screenshots.md](docs/screenshots.md)) |

The mouse works in every menu: hover a button to select it and click to act on it (on an option, a click steps it
forward). The how-to-play list scrolls with the wheel, by dragging, or with the right stick. The UI demo's hints name
the keys or pad buttons of whichever device you used last.

## Layout

```
engine/   static libraries (engine::core, engine::platform)
  include/  application/ audio/ collision/ content/ core/ data/ debug/ ecs/ graphics/ grid/ input/ maps/ save/ sequence/ tilemap/ ui/
  src/
devui/    engine::devui, Dear ImGui overlay host and performance widget (ENGINE_BUILD_DEVUI)
editor/   engine::editor, the optional Dear ImGui editor (ENGINE_BUILD_EDITOR)
scripting/  engine::scripting, the optional Lua module (ENGINE_BUILD_SCRIPTING)
tools/    engine_pack, the asset-pack tool
scripts/  release and packaging scripts
cmake/    CMake helpers (the asset-pack function, the Visual Studio solution filter)
screenshot/  where Debug builds save screenshots (git-ignored, see docs/screenshots.md)
changelog.d/  one small file per change, folded into CHANGELOG.md at release
game/     Tangle Run, the game executable
  assets/   mazes, levels, scenes, sprites, font and music, copied next to the executable on every build
  include/ src/
tests/    Catch2 unit tests for the engine and the game's SDL-free logic
benchmarks/  Catch2 benchmarks for Registry iteration and component add/remove churn
docs/     roadmap, style guide, coding standard, API stability, file formats, a guide per engine feature, and decision records
thirdparty/SDL   SDL3, as a git submodule
thirdparty/imgui   Dear ImGui, as a git submodule (only needed with ENGINE_BUILD_EDITOR or ENGINE_BUILD_DEVUI)
thirdparty/stb_vorbis   the stb_vorbis Ogg Vorbis decoder (public domain / MIT), vendored
```

## Building

Requires CMake 3.25+ and a C++20 compiler. SDL3 is a submodule, so clone with it:

```bash
git clone --recurse-submodules https://github.com/brian-md-rose/ecs-engine.git
```

In an existing clone:

```bash
git submodule update --init
```

**Windows (Visual Studio 2026):**

```bash
cmake --preset msvc
cmake --build --preset debug
ctest --preset debug
```

Open `build/msvc/EcsEngine.slnx` in Visual Studio to debug; `game` is the startup project. To see only our own projects, open `build/msvc/EcsEngine-own-projects.slnf` instead (written at configure time; the ThirdParty projects still build as dependencies but are not listed).

**Linux / macOS (Ninja):**

```bash
cmake --preset ninja-clang
cmake --build --preset ninja-clang
ctest --preset ninja-clang
```

Options:

- `-DENGINE_BUILD_TESTS=OFF` skips the tests.
- `-DENGINE_BUILD_BENCHMARKS=OFF` skips the benchmarks (with the tests also off, Catch2 isn't
  downloaded).
- `-DENGINE_BUILD_GAME=OFF` builds the engine only.
- `-DENGINE_BUILD_DEVUI=ON` builds the Dear ImGui overlay host and performance widget without the editor, and `tangle_run_devui` (off by default; same submodule, see [docs/devui.md](docs/devui.md)).
- `-DENGINE_BUILD_EDITOR=ON` builds the editor and `tangle_run_editor` (off by default; run `git submodule update --init thirdparty/imgui` first, see [docs/editor.md](docs/editor.md)).
- `-DENGINE_BUILD_SCRIPTING=ON` builds the Lua module and fetches its pinned Lua and sol2 sources. It is off by default, but building the sample game (`ENGINE_BUILD_GAME`, on in a top-level build) turns it on by itself, since Tangle Run runs its rules and enemy AI in Lua. A project that uses the engine as a dependency has to turn it on itself. See [docs/scripting.md](docs/scripting.md).

**Benchmarks:** `engine_benchmarks` times `Registry::Each` and component add/remove churn at
1k, 10k and 100k entities. Timings only mean something in an optimized build, so they have
their own presets and aren't run by `ctest`:

```bash
# Windows: Release build with the msvc configure preset
cmake --build --preset bench
build/msvc/benchmarks/Release/engine_benchmarks.exe

# Linux / macOS: Release, engine and benchmarks only
cmake --preset ninja-bench
cmake --build --preset ninja-bench
./build/ninja-bench/benchmarks/engine_benchmarks
```

Pass `[iteration]` or `[churn]` to run one group, and `--benchmark-samples 20` for a quicker run.

All targets build with every warning enabled and warnings as errors (`/Wall /WX /analyze` on
MSVC), so new warnings fail the build. Code style is in [docs/STYLE.md](docs/STYLE.md) and the rules checked in CI are in [docs/coding-standard.md](docs/coding-standard.md).

## License

MIT, see [LICENSE](LICENSE).
