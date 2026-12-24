# Lights and dark rooms

Provisional (`graphics/light.hpp`). Works on every SDL backend; no shaders.

Put a `Light` next to a `Transform` (the Transform is the light's centre) and turn lighting on in the `Renderer2D`:

```cpp
auto& lighting = renderer2d.Lighting();
lighting.enabled = true;
lighting.ambient = {40, 40, 70};   // the dark: unlit areas are multiplied by this (white = no darkening)
lighting.litBelowLayer = 8;        // layers 0-7 are lit; layer 8 and up (HUD, menus) stay bright

registry.Add<graphics::Transform>(torch, graphics::Transform{.position = {120, 80}});
registry.Add<graphics::Light>(torch, graphics::Light{.radius = 64, .color = {255, 170, 90}, .flicker = 0.2f});
```

How it works: after the layers below `litBelowLayer` are drawn, the renderer fills a small light map with `ambient`, adds a soft round gradient for each light, and multiplies the picture by it. Then the layers from `litBelowLayer` up are drawn. With `enabled = false` (the default) nothing extra is drawn.

## Light

| Field | Meaning |
|---|---|
| `radius` | world units; the camera zoom scales it |
| `color`, `intensity` | the colour added at the centre is `color * intensity` (intensity 0-1) |
| `falloff` | `Smooth` (default), `Linear` or `Hard` |
| `flicker`, `flickerSpeed`, `flickerPhase` | brightness wavers between `1 - flicker` and 1; give neighbours different phases |

Flicker follows `Lighting::time`. Add the fixed step to it each update (`renderer2d.Lighting().time += dt`); it never reads the wall clock, so a replay flickers the same.

## Lighting settings

- `ambient`, `enabled`, `litBelowLayer` as above.
- `lightMapDivisor`: 2 (default) draws the light map at half size and stretches it smoothly: softer and cheaper. 1 is full size.
- `maxLights` (default 64): when more are in view, the ones nearest the middle of the screen are kept.
- Lights outside the view and `Hidden` lights are skipped. `renderer2d.LightCount()` says how many were drawn.

## Glow in the dark

A sprite or shape with `BlendMode::Additive` (see [blending](blending.md)) on a lit layer is darkened with everything else. To have it shine in the dark, put it on a layer at or above `litBelowLayer`, or put a `Light` under it.

## Sharing the settings with scripts and a system

The Renderer2D keeps its own `Lighting` by default. To let scripts and a system reach it, make it a world resource and point the renderer at it:

```cpp
renderer2d.UseLighting(world.resources.Emplace<graphics::Lighting>());
scheduler.Add(ecs::Phase::Update, ecs::LightingSystem); // adds the step to Lighting::time for flicker
```

Lua then has `Lighting.SetEnabled(bool)`, `Lighting.IsEnabled()`, `Lighting.SetAmbient(r, g, b)` (0 to 255), `Lighting.Ambient()` and `Lighting.SetLitBelowLayer(n)`. Each returns false (or does nothing) when the world has no `Lighting` resource. Lights are the `Light` component, so `entity:Add("Light")` and `entity:Set("Light", {radius = 64, flicker = 0.2})` work, and a scene file can hold them.

The editor draws a ring at the radius of each selected light.

## Not included

Shadows (walls blocking light), cone lights and normal maps. Lights are plain circles.
