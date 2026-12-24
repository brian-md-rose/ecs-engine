# Blending

`Shape`, `Sprite` and `ParticleEmitter` have a `blend` field:

- `BlendMode::Alpha` (the default): drawn over what is behind it, as see-through as its alpha says.
- `BlendMode::Additive`: its colours are added to what is behind it, so it only ever brightens. Use it for glows, fire, sparks and light beams. Black adds nothing, so a soft round sprite with a black edge makes a glow with no visible box.

```cpp
registry.Add<graphics::Shape>(lamp, graphics::Shape{.kind = graphics::ShapeKind::Circle, .radius = 12,
                                                    .color = {255, 180, 80, 90}, .layer = 5,
                                                    .blend = graphics::BlendMode::Additive});
```

In a scene file: `"blend": "Additive"`. Leaving it out means Alpha.

Order still follows layers: an additive entry draws in its layer like any other, over what is on lower layers and under what is on higher ones. Neighbouring entries with the same blend share one draw call; a change of blend starts a new one.

Particles take the emitter's `blend`, so `ParticleEmitter{.blend = BlendMode::Additive}` gives glowing sparks.
