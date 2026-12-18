# Physics bodies

Velocity, gravity, drag and bounce for entities, resting against the tile grid and solids. Header `collision/physics.hpp` (Provisional, like the rest of `collision/`). It builds on the pixel mover in [collision.md](collision.md), so nothing tunnels through a thin wall and the results do not depend on how floats round.

```cpp
registry.Add<collision::Velocity>(ball, {});
registry.Add<collision::RigidBody>(ball, collision::RigidBody{.bounce = 0.6f});
registry.Add<collision::Collider>(ball, collision::Collider{.kind = collision::ColliderKind::Circle, .radius = 4});
registry.Add<collision::BodyContacts>(ball, {});            // optional: what it is touching

auto& physics = world.resources.Emplace<collision::PhysicsWorld>();
physics.gravityY = 900.0f;                                   // units per second per second, y is down
physics.tiles = &tileGrid;                                   // from BuildTileGrid; not owned
scheduler.Add(ecs::Phase::Update, collision::PhysicsSystem);
```

Each update, a `Velocity` + `RigidBody` entity with a `Transform` gets gravity (`PhysicsWorld` gravity times `gravityScale`), then drag, then the speed limit, then moves. With a `Collider` it moves a whole pixel at a time against `PhysicsWorld::tiles` and `solids`; without one, or with `collide = false`, it just moves.

- `drag` is the fraction of speed lost per second (2 stops a body in half a second). `maxSpeed` 0 means no limit.
- `bounce` 0 stops dead against something; 1 comes back as fast as it arrived. Hits slower than `PhysicsWorld::restSpeed` (24 by default) do not bounce, so a ball settles instead of jittering.
- Your own systems set `Velocity` (jump, walk, knock-back). Systems that change it should run before `PhysicsSystem`.
- A circle collides as its bounding box against tiles. Rotation and scale are ignored, like the rest of collision.
- `BodyContacts` (optional) says which sides are touching something after the move; `down` means standing on something. Use it for "can jump".
- Slopes and one-way platforms work as in the mover. `stepUp` and `snapDown` are not used here; use `MoveX`/`MoveY` yourself for a character that needs them.
- Solids (doors, platforms) are in `PhysicsWorld::solids`; moving them and carrying riders is `MoveSolid`.

Not here yet: bodies pushing each other, mass, and friction on the ground.

## Water zones (`WaterZone`, `Submerged`)

A `WaterZone` (width, height; the entity's Transform is the top-left) changes how bodies move while their centre is
inside it: gravity is times `gravityScale` (default 0.25; 0 floats), `drag` is added to the body's own (default 3), and
`maxSpeed` caps the speed (0 for no extra cap). It works for any `Velocity` + `RigidBody`, with or without a
`Collider`, and the first zone in scene order wins (lowest `StableId`, else top-left; not entity number) where they overlap. A body that also has a `Submerged`
component gets `inWater` and `depth` (the share of its collider under the zone, 0 to 1) each step, so the game can
switch to swim controls, or lower its jump, without testing boxes itself. Zones are registered for scenes as
`WaterZone`; `Submerged` is runtime only. Swimming itself (stroke and surfacing) is the game's, using `Velocity`.

A body you step yourself (a plain `Body` in your own code, not a `PhysicsSystem` body) asks directly:
`collision::FindWaterZone(registry, pixelBox)` returns the zone (a `WaterHit` with its entity, a copy of its settings and
`depth`) whose area holds the box's centre, or nothing. Zones are read on every call, so a flooding room can change a
zone's Transform y and height each frame.

## Moving platforms and pushable crates (`collision/platforms.hpp`)

`MoveSolid` (in `collision/mover.hpp`) already carries and pushes plain `Body` values. For ECS bodies:

```cpp
registry.Add<collision::PlatformRider>(player);   // a body you move yourself; bodies with a RigidBody need no tag
auto crushed = collision::MovePlatform(registry, physics, 0, dx, dy);   // physics.solids[0], whole pixels
```

`MovePlatform` moves the solid, carries every Transform + Collider entity standing on it, pushes ones in its way,
writes their positions back, and returns the entities that were crushed (the game decides what that means).

```cpp
registry.Add<collision::Pushable>(crate);         // add a RigidBody too if it should fall
const collision::Contacts hit = collision::PushMove(registry, physics, player, walkSpeed * dt);
```

`PushMove` walks the pusher horizontally against tiles and solids and shoves `Pushable` crates ahead of it, up to
`maxChain` (default 3) crates in a row; a crate against a wall (or too long a row) stops the pusher, and `hit.left` or
`hit.right` says so. Crates do not push back, have no mass and slide with no friction; they fall under `PhysicsSystem`
if they have a `RigidBody`. Both tags are registered for scenes.

For code that keeps its own `Body` values (no Transform or Collider on the player), `PushMove(Body& pusher, dx,
std::span<Body> crates, const Scene&, maxChain)` is the same push on plain bodies. `AppendBodySolids(registry, solids,
grid, options)` appends the boxes of `Pushable` (and optionally `PlatformRider` or `RigidBody`) entities to a `Solid`
list, so a `Scene` built for your own bodies collides with crates made as entities. A one-way `Solid` still works
through `MovePlatform`: riders on top are carried, bodies inside it are not pushed.
