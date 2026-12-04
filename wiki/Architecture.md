# Architecture

## Two libraries

- **`engine::core`**: no SDL, no window, no audio. The ECS, scheduler, states, events, scenes and type registry, JSON, random, input types, tile maps, UI logic and draw batching. Headless tools and tests link this.
- **`engine::platform`**: adds the SDL3 window, renderer, audio device and the application loop. SDL types stay out of public headers.
- **`engine::editor`** (optional): the Dear ImGui editor.

```
engine/include/  application/ audio/ core/ debug/ ecs/ graphics/ grid/ input/ ui/ tilemap/
editor/          engine::editor
game/            Tangle Run
tests/ benchmarks/ docs/
```

## ECS

- `Entity` is an index plus a generation, so stale handles are detected. Debug builds assert on dead entities and missing components.
- Components live in sparse-set `ComponentPool`s. `Registry::Each<A, B>(...)` walks the smallest pool; `Without<T>` excludes.
- `OnAdd<T>` / `OnRemove<T>` hooks run when a component changes.
- `CommandBuffer` creates and destroys entities safely during iteration.
- `ecs::Parent` plus `LocalTransform` give parent/child placement; `DestroyWithChildren` removes a tree.

## Game flow

- **Resources**: one-of-a-kind data (maze, score, state) in typed `Resources` ([ADR 0001](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/decisions/0001-shared-game-data.md)).
- **Scheduler**: systems run in phases (input, update, late update, render), each with an optional run condition. Every system is timed.
- **States**: `State<T>` / `NextState<T>`, enter and exit systems, `InState` conditions, `DespawnOnExit`/`DespawnOnEnter`; transitions apply once per update ([ADR 0003](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/decisions/0003-game-states.md)).
- **Events**: a typed bus so scoring, audio and UI stay decoupled ([ADR 0002](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/decisions/0002-events.md)).
- **Loop**: fixed 60 Hz update, variable-rate rendering.

## Rendering and input

A batched 2D renderer draws shapes, sprites and bitmap-font text from one atlas. The camera scales a fixed logical resolution to the window and can zoom, shake and follow. `ScreenSpace` ignores the camera; `ClipRect` clips. One `Input` aggregate per update holds keyboard, mouse and gamepads.

## Decisions and style

Architecture decision records are in [docs/decisions](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/decisions). Style: [STYLE.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/STYLE.md). Memory notes: [MEMORY.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/MEMORY.md).
