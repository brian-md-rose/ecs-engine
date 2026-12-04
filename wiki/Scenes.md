# Scenes

A scene is a set of entities and components saved as JSON, so a game describes its starting entities as data. It lives in `engine::core` (no SDL, no editor). Full guide: [docs/scenes.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/scenes.md); design: [ADR 0004](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/decisions/0004-reflection-and-scenes.md).

## Type registry

C++ has no reflection, so each component is described once, next to the component:

```cpp
types.Register<Follow>("Follow")
    .Field("target", &Follow::target)
    .Field("speed", &Follow::speed, {.min = 0, .max = 10});
types.RegisterTag<Enemy>("Enemy");
engine::ecs::RegisterEngineComponents(types);   // Name, Parent, Transform, Sprite, ...
```

- The registered name is what files call the component. **Renaming it breaks old files.**
- Fields need a `FieldCodec<T>` (built in: bool, integers, float/double, string, `Entity`, enums by name, `Color`, `Position`, `Scale`, `PixelRect`, vectors). A type with no codec fails to compile.
- `.Runtime()` components are never saved. Components must be default-constructible; missing fields keep defaults.
- A round-trip test catches a registration block that has fallen behind its component.

Entity references are saved as ids and remapped on load. Scenes also carry settings such as camera position and zoom and background colour.

## Used by

The editor edits scenes; Tangle Run's menus and mazes are scenes in `game/assets/scenes/`.
