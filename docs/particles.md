# Particles

Sparks, dust, smoke and explosions. Header `ecs/particles.hpp` (Provisional).

Put a `ParticleEmitter` on an entity that has a `Transform`, and add `ecs::ParticleSystem` to the scheduler's Update phase:

```cpp
registry.Add<graphics::Transform>(torch, graphics::Transform{.position = {120, 80}});
registry.Add<ecs::ParticleEmitter>(torch, ecs::ParticleEmitter{.rate = 30, .angle = -90, .spread = 40});
scheduler.Add(ecs::Phase::Update, ecs::ParticleSystem);

ecs::Burst(registry, torch, 20);   // a one-off, e.g. a hit spark
```

Each particle is an entity with a `Transform`, a circle `Shape` and a `Particle`. It moves, fades from `startColor` to `endColor`, shrinks to `endScale` times its size, and is destroyed when its life is up. Because they are plain entities, they are drawn on the `layer` you set, hidden by `Hidden`, and show in the editor's hierarchy while playing.

- Time is fixed updates, so the time scale slows particles too.
- `angle` is in degrees, 0 pointing right and clockwise on screen (-90 is up); `spread` is the cone width (360 goes every way).
- `active = false` stops the steady stream; a burst still goes off.
- The `ParticleSettings` resource (created on first use) has `maxParticles` (default 4000: no emitter spawns past it) and a seeded `random`. Seed it and the same sparks come every run.
- Particles over the cap are dropped, not saved up for later. A burst on an emitter with no `Transform` waits until it has one.
- Emitters are saved in scenes. `Particle` is runtime only.

## Cleaning up

- **Emitters own their particles.** A particle is destroyed on the first update after its emitter is gone, so a room that unloads (`maps::DespawnMap` removes the emitter with everything else it owns) takes its sparks along. Set `ownParticles = false` on an emitter to let its particles finish their life instead.
- **Fire and forget.** `ecs::BurstAt(world, look, position, count, owner)` spawns a one-off burst with no emitter entity, so there is nothing to clean up. `look` is a `ParticleEmitter` used only for its look (life, speed, cone, size, colours, gravity, layer). Pass an `owner` (any entity of the room) and the burst is cleared when that entity is destroyed; with no owner the particles live out their life. It returns how many were spawned (fewer than `count` at the cap).
- **Clear everything.** `ecs::ClearParticles(registry)` destroys every particle at once, for a restart or scene change.

Not here yet: sprite particles, emitter shapes (a line or a ring), and sub-emitters.

Set `blend` to `Additive` for glowing particles (see [blending](blending.md)).
