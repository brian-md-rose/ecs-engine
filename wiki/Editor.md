# Editor

An optional Dear ImGui editor, off by default and Windows-only in CI. Reference: [docs/editor.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/editor.md).

## Build

```
git submodule update --init thirdparty/imgui
cmake -S . -B build/editor -DENGINE_BUILD_EDITOR=ON -DENGINE_BUILD_SCRIPTING=ON
```

This turns on `ENGINE_BUILD_DEVUI` too (see [docs/devui.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/devui.md): ImGui overlay and performance widget without the editor). It adds `engine::editor`, `tangle_run_editor` and (with tests on) `editor_tests`.

## Two modes

- **Overlay**: `tangle_run_editor --overlay` shows ImGui over the running game; F1 toggles it.
- **Standalone editor**: scene files, a Viewport with picking and move/rotate/scale gizmos, Play and Stop, a Game panel beside the Viewport, undo/redo.

## Panels

| Panel | Does |
|---|---|
| Hierarchy | entity tree by `Parent`, multi-select, drag to reparent, duplicate, delete |
| Inspector | edits registered components; multi-entity editing; copy/paste values |
| Scene | camera and background settings |
| Assets | sprites, fonts, sounds and scenes; import settings; drag and drop onto the Viewport |
| Console | engine log with filters; click a message to see its source line |
| Profiler | frame graph, component counts, per-system timings while playing |
| Build settings | package the game with chosen scenes and a startup scene |

Also: prefabs, tile tools (brush, line, rectangle, fill, copy/stamp), docking, Play from here, pause/step/speed/mute.

## Extending from a game

`EditorGameConfig` takes a registration block, per-component Inspector widgets, commands for the Inspector and Hierarchy menus, and a menu callback.
