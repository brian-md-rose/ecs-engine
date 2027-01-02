# Roadmap

ecs-engine is a general-purpose 2D engine. Its sample game, **Tangle Run**, is an original maze-chase game
that tests it. The approach was **engine-first**: nearly every phase added a reusable engine system, and the
game stayed a thin layer on top.

Decisions that still hold:

| Area     | Choice                                                        |
|----------|---------------------------------------------------------------|
| Platform | SDL3, vendored as a git submodule in `thirdparty/SDL`         |
| Testing  | Gameplay logic stays SDL-free so it can be unit-tested on CI  |
| Levels   | Scene files (JSON) under `game/assets/scenes`                 |

## Done

Every phase below shipped. The [changelog](../CHANGELOG.md) says which release carried each item.

- **Phases 0 to 2: core.** Hardened ECS (dead-entity asserts, `Entity::Null`, command buffer), SDL3 platform layer
  (window, input, fixed-step `Application`), batched 2D renderer, phased `Scheduler`.
- **Phases 3 to 6: the game.** Maze loading, grid movement, rules and events, enemy AI. See
  [maze-format.md](maze-format.md), [enemies.md](enemies.md) and [difficulty.md](difficulty.md).
- **Phase 7: polish.** Bitmap font, SDL3 audio, sprite sheets, pause and title screens. See
  [pixel-sheets.md](pixel-sheets.md).
- **Phase 8: states and screens.** `State`, `NextState`, `DespawnOnExit`, sub-states
  ([0003](decisions/0003-game-states.md), [screens.md](screens.md)).
- **Phase 9: queries, hooks and hierarchy.** `Without`, `Optional`, `OnAdd` and `OnRemove` hooks, parent and
  child entities.
- **Phases 10 to 12 (v0.2.0 to v0.5.0).** JSON and a seeded RNG, mouse, text input, camera zoom, UI, window
  settings, gamepads and audio files.
- **Editor (v0.6.0 onward).** Type registry, JSON scenes, an ImGui editor with play mode, prefabs (with
  overrides), tile tools, asset browser, profiler and build settings. See [scenes.md](scenes.md),
  [editor.md](editor.md) and [ADR 0004](decisions/0004-reflection-and-scenes.md).
- **devui (v0.16.0).** Dear ImGui split from the editor into `engine::devui` ([devui.md](devui.md)).
- **Runtime features (v0.17.0 onward).** Collision and physics, particles, camera effects and zones, 2D lights,
  localization, animator graphs, mixer groups, data tables, encrypted asset packs, Lua scripting, and Linux and
  web packaging. Each has its own page under `docs/`.

## Not started

- Animation clips panel in the editor, auto-tiling, Lua coroutine waits, a macOS editor build (Windows is the
  supported editor platform; CI also builds and tests it on Linux).

## Open questions

- Game name and character designs for Tangle Run.
