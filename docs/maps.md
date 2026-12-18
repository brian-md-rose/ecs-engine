# Maps, warps and persistent entities

`engine::maps` (`maps/maps.hpp`) moves a game between maps: which entities belong to a map, doors that lead
to another, entities that come along, and the fade that carries the player through. It does not know how a map
is made. A game loads a map any way it likes (a scene file with `LoadSceneFile`, a function) and tags what it
creates with `MapOwner`.

## Ownership

| Component | Meaning |
| --- | --- |
| `MapOwner{map}` | belongs to the map with this name |
| `Persistent` | survives map changes, with everything under it (`Parent`), even with a `MapOwner`; if its parent is despawned its `Parent` is removed |
| `Warp` | a door, stairs or edge: stepping onto `column`, `row` goes to `toMap` |
| `SpawnPoint{name, column, row, facing}` | a named place to arrive |
| `WarpTrigger` | tag for the actor that takes warps: the player |

`DespawnMap(registry, "town")` destroys what the town owns and keeps the rest; `DespawnAllMaps` clears every owned
entity. Entities with no `MapOwner` (a camera, UI) are never touched. All of these components are registered, so
a scene file or the Inspector can place warps and spawn points. Put `MapOwner` on a map's tile layers, tileset,
warps, NPCs and spawn points, either in the scene file or after loading.

A warp can say `toColumn`, `toRow` and `toFacing`, or name a `toSpawn` in the target map (which wins, if the
map has it), so a door does not depend on the other map's layout.

## Changing map

```cpp
auto& transition = world.resources.Emplace<maps::MapTransition>();
transition.fadeOutSeconds = 0.25f;
transition.load = [&](ecs::World& w, const maps::WarpTarget& target)
{
    maps::DespawnMap(w.registry, currentMap);
    LoadMyMap(w, target.map);                       // creates entities, each with a MapOwner
    currentMap = target.map;
    maps::PlaceActor(w.registry, player, target);   // on the spawn point, or the cell, facing as set
};
world.resources.Emplace<graphics::ScreenFade>();   // with the Renderer drawing it (see the fade in the game)

scheduler.Add(ecs::Phase::Update, "GridActor", grid::GridActorSystem);
scheduler.Add(ecs::Phase::Update, "Warp", maps::WarpSystem);
scheduler.Add(ecs::Phase::Update, "MapTransition", maps::MapTransitionSystem);
```

When a `WarpTrigger` actor finishes a step onto a `Warp`, `WarpSystem` calls `MapTransition::Request`. The screen
fades to `ScreenFade`'s colour, `load` runs while it is covered (so nothing of either map shows), and it fades
back. While `Busy()` the game should skip reading input, and `WarpSystem` ignores arrivals, so a step cannot be
taken into a map that is about to go. `load` runs inside the update and must not touch the `MapTransition` resource itself. Without a `ScreenFade` resource the change simply happens at once. Game code can also call `Request` (a cutscene, a teleport spell).
`PlaceActor` also sets the actor's `Interpolation` so it is drawn on its new cell at once; reset a
`FollowCamera`'s `CameraFollowState` after a change too, so the camera cuts to the new map instead of gliding

For maps stored as scene files, `maps::LoadMapScene(registry, types, file, map)` loads one and tags every entity
that has no `MapOwner` with `MapOwner{map}`, so `DespawnMap` removes it all later; the result carries the load's
errors and warnings. `maps::FirstSpawn(registry)` is the first `SpawnPoint` the scene listed (for a new game, where no
warp names one), and `PlaceActorAt(registry, actor, cell)` stands an actor on a cell you already have.
across it.

Maps joined at their edges (walking off one map into the next with no fade) are not part of this yet.

## Doors for free movement (`maps/portals.hpp`, Provisional)

`Warp` is a grid cell and needs a `GridActor`. For a platformer or an action game that moves freely, use a
`Portal`: a rectangle (the entity's Transform is the top-left, `width` and `height` the size) with `toMap` and
`toSpawn`. Put a `FreeSpawn` (a `name` and a `facing` of 1 or -1) in the target map at the arrival point, and a
`PortalTrigger` tag on the player. All four are registered for scenes.

```cpp
scheduler.Add(ecs::Phase::Update, maps::PortalSystem);   // before MapTransitionSystem
transition.load = [&](ecs::World& w, const maps::WarpTarget& t) {
    maps::DespawnMap(w.registry, current);
    LoadMyScene(w, t.map);
    maps::PlaceAtFreeSpawn(w.registry, player, t.spawn);   // position, zero Velocity, no slide
};
```

The player's `Collider` (or its Transform position as a point, with none) must overlap the rectangle, and the
fade, input lock (`MapTransition::Busy()`) and `load` callback are the grid maps' own. `FirstFreeSpawn` and
`PlaceAt` are for a new game's first map. `TouchedPortal(registry)` is the query without the system.
