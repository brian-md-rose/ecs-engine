# Tile maps

`engine::tilemap` (in `engine::core`) holds a map as a few big arrays instead of one entity per tile. Use it for
top-down tile games. A game whose tiles are individual objects can keep entities: Tangle Run draws its walls as one
layer (`SpawnWallLayer`) but keeps pellets, doors and spawns as entities, because they are eaten, animated or looked up.

A map is:

- one **Tileset** entity: the part of the atlas holding the tiles, the tile size, and flags per tile;
- one or more **TileLayer** entities (ground, objects, above the player), each with a `Transform` for its
  top-left corner, a pointer to the tileset, a size and the tile numbers.

```cpp
const Entity tileset = registry.Create();
registry.Add<Tileset>(tileset, Tileset{.source = {0, 64, 160, 80},   // 8 x 4 tiles of 20 px in the atlas
                                       .tileWidth = 20, .tileHeight = 20,
                                       .flags = {0, kSolid, kWater}}); // tile 1 plain, 2 solid, 3 water

const Entity ground = registry.Create();
registry.Add<Transform>(ground, Position{0, 0});
TileLayer layer{.tileset = tileset, .tiles = {}, .layer = 0};
ResizeLayer(layer, 100, 100);
SetTile(layer, {3, 4}, 2);
registry.Add<TileLayer>(ground, std::move(layer));
```

## Tile numbers and size

- A cell holds `0` (empty) or `n`, the n-th tile of the tileset, counted left to right and top to bottom.
  A zero-filled layer is an empty layer.
- The **tile size is data**: `Tileset::tileWidth` and `tileHeight`. Nothing in the engine assumes 16 or 20.
  At 640 x 360, 20 px tiles show exactly 32 x 18 cells; 16 px tiles show 40 x 22.5.
- `Tileset::source` is read in equal cells with no gaps. Tiles past the picture's size are blank.

## Drawing

`DrawBatch` draws every `Transform` + `TileLayer` entity, cutting each tile from the batch's atlas, and creates
quads only for cells the camera can see (and the clip, if any). A 100 x 100 layer costs what the screen shows.
Tiles are placed on whole pixels, so adjacent tiles never leave seams, and scale with `Camera::zoom`.

`TileLayer::layer` orders it with sprites, shapes and text (ascending). Put the ground low, objects at the
characters' layer, and tree tops above them. Within one layer, shapes draw first, then sprites, then tiles, then text.

## Properties and collision

`Tileset::flags[n - 1]` holds the flags of tile `n`. The engine names some (`kSolid`, `kWater`,
`kOneWayUp/Down/Left/Right`); a game uses `kFirstGameFlag` (bit 8) and up for its own.

- `CellFlags(registry, cell)` ORs the flags of that cell in every layer with `TileLayer::properties` on. Layers of a
  map share one origin and size. A cell outside the layers reads as `kSolid`, so nothing walks off the map.
- `FlagsAt(registry, layer, cell)` reads one layer.
- `CellAt` and `CellOrigin` convert between pixels (relative to the layer's top-left) and cells.
- Turn `properties` off for decoration whose tiles should not count.

## Scenes and the editor

`Tileset` and `TileLayer` are registered with the type registry, so scene files save them and the
Inspector shows them. The long arrays (`tiles`, `flags`) are written as JSON arrays and shown in the Inspector as a
length only.

To paint a layer, give the editor `TileLayerTool()` as `EditorGameConfig::gridTool`
(`editor/tilelayertool.hpp`). The Viewport then offers the brush, line, rectangle, fill, copy and stamp tools on the
first layer (or the one a callback picks). With two or more layers the Viewport shows a **Layer** list (layers are
named by their `Name`, else "Layer <id>") to choose which one is painted, and a **Properties** checkbox that washes
each cell by its flags (all layers with `properties` on, as `CellFlags` reads them): red solid, blue water, yellow
ledge, green the game's own flags. Cells no layer with `properties` covers are left plain, although `CellFlags` reads them as solid. Only the cells on screen are drawn. Other tools can add washes through `GridTool::overlays`. The palette lists tile
numbers for now, one for each tile of the layer's tileset (read each frame, so a new sheet needs no change; `TileLayerTool(n)` fixes the count instead); a picture palette comes with the rest of the editor work for tile maps.

For warps, spawn points and NPCs, wrap the tool: `WithMapObjects(TileLayerTool())` (`editor/mapobjecttool.hpp`)
adds **Warp** and **Spawn point** to the palette (a click puts one on the cell; set its target, spawn name and facing in
the Inspector) and draws a marker for every `Warp`, `SpawnPoint` and `GridActor` on the Viewport: a box, an arrow for
the way it faces and its name. The eraser removes the objects on a cell as well as the tile; Copy, Stamp and Fill
work on tiles only. Other tools can add marks through `GridTool::markers`.

## Walking on the map: `GridActor`

`engine::grid::GridActor` (`grid/gridactor.hpp`) is a character that steps one cell at a time. Put it on an entity
with a `Transform`; the system keeps the Transform on its cell and slides it along each step, so adding a
`graphics::Interpolation` draws it smoothly between updates (set `snapDistance` to a couple of tiles so a warp
is not slid).

```cpp
scheduler.Add(Phase::Update, "Walk", WalkInput);                       // calls Request(...) on the player
scheduler.Add(Phase::Update, "GridActors", engine::grid::GridActorSystem);
```

```cpp
void WalkInput(World& world, const FrameContext& context)
{
	// ... pick a Direction from the keys or gamepad, then:
	Request(world.registry, player, direction, running);   // each update the key is held; Direction::None to stand
}
```

- `GridActor` holds what a scene saves (cell, facing, speeds, `solid`, `blockedBy`). What changes every update is in a
  separate runtime component, `GridMotion`, which `Request` or `UpdateGridActors` adds: the game writes only `wanted`
  and `running` (through `Request`); `bumped`, `arrived`, `stepping` and `progress` are the system's, read them with
  `registry.TryGetComponent<GridMotion>(e)` or `MotionOf(registry, e)`. An actor that has never moved has no
  `GridMotion` and counts as standing.
- A step is asked for with `Request`, once per update while the input is held. Asked while standing, the actor
  turns to face that way and starts the step if the map allows it; otherwise it only turns and `bumped` is set (for
  a bump sound or animation). A step in progress always finishes, so a tap moves exactly one cell.
- Holding the direction chains steps with no pause, and the leftover time of a step carries into the next, so a
  second of movement ends in the same place however the frames fall.
- `speed` and `runSpeed` are cells per second. `arrived` is set for the update in which a step ends: the moment for
  warps, encounters and signs.
- What stops it: `blockedBy` flags on the cell (default solid and water; a swimmer clears `kWater`), the edge of
  the map, a cell with one-way flags entered the wrong way (`kOneWayDown` is a ledge that is only entered moving
  down), and another `solid` actor on or stepping into the cell (`ActorAt`, `CanStep`).
- `CellInFront` is the cell the actor faces: look it up for a sign or someone to talk to.
- The map comes from the first `TileLayer` with `properties` on, a `Transform` and a valid tileset
  (`tilemap::FindMapGrid`), and `CellFlags` reads every layer with `properties` on, so give a map's layers the same
  origin and size. One map is active at a time, and a world with no map moves nothing.
- Cost: starting a step looks at every other actor, so the work grows with the square of the number of actors that
  start steps in one update. That is fine for the dozens of characters a town holds; a crowd of hundreds would want
  an occupancy grid.

Tangle Run's continuous, Pac-Man style movement in `game/` is separate and unchanged.

## Following with the camera

`graphics/camerafollow.hpp` keeps the view on a point and inside the map:

```cpp
// In a Render-phase system, each frame, with the player's drawn (interpolated) position:
const auto grid = tilemap::FindMapGrid(world.registry);
const Position target = engine::grid::ActorCentre(*grid, actor, motion);     // or any world point
FollowCamera(camera, followState, target, tilemap::MapBounds(world.registry), {.smoothing = 0.0f}, dt);
```

- `MapBounds` is the map's world rectangle. The view stops at its edges, and on an axis where the map is smaller than
  the view, the map is centred (a small room sits in the middle of the screen).
- `smoothing` 0 puts the view on the target at once, so the result does not depend on the earlier frame and can be
  recomputed every frame from the drawn position (no jitter against an interpolated character). Above 0 it is a
  time constant in seconds: the view closes 63% of the gap in that time at any frame rate.
- `roundToPixels` (on by default) keeps the view on whole pixels, so tiles and sprites do not shimmer. The exact
  position is kept in a `CameraFollowState` you hold beside the camera, so rounding does not stall a slow glide.
- `offset` shifts the target, to look ahead of a character.
- To cut to a new place (a warp, a screen transition) set `camera.position` and reset the state (`followState = {}`), or the
  view glides from where the state last was. `CameraPositionFor` gives the position without moving anything, for a cut or a screen transition.

## Animation by facing, and drawing order

**Clips per facing.** `grid/gridanimation.hpp`: give an actor a `GridActorAnimations` (idle, walk and optionally
run clips for up, down, left and right, cut from the game's character sheet; `mirrorLeft` reuses the right clips
flipped) and an `Animation`. Add `GridActorAnimationSystem` to LateUpdate before `graphics::AnimationSystem`: it
plays idle while standing and walk or run while stepping, and keeps a clip that is already playing.

**Frame events.** `graphics::AnimationSystem` publishes `AnimationFrameChanged{entity, frame}` on the world's event
bus when an animation moves to a new frame (nothing is done if nobody subscribes). A footstep is a handler that
plays a sound on the frames where a foot lands.

**Y-sorting.** Give a sprite the `YSort` component and, within its draw layer, it is drawn in order of its bottom
edge (plus `YSort::offset`, negative to sort by a point above the feet). A character then walks in front of what
is higher on the screen and behind what is lower. Everything without `YSort` in the layer (tiles, shapes, text)
draws first. Set `TileLayer::ySort` to sort a layer's tiles the same way, each by its own bottom edge: build a
tree as a column of tiles in a y-sorted layer and the character passes behind its top and in front of its base.

## Paths and line of sight

`grid/pathfinding.hpp` finds ways across the map and the lines an actor looks along. It reads the map the way
`GridActor` moves on it (`CellFlags`, ledges, solid edges), so a path found here is a path an actor can walk.

```cpp
const auto path = grid::FindPath(world.registry, grid::CellOf(npc), target);   // cells to step on, not the start
if (!path.empty()) grid::Request(world.registry, npc, grid::DirectionTo(grid::CellOf(npc), path.front()));

if (grid::SeesInFacing(world.registry, grid::CellOf(trainer), trainer.facing, 5, grid::CellOf(player)))
    StartBattle();
```

`FindPath` is A* over four directions and returns an empty path if there is none. `PathOptions` sets the flags that
stop the walker (`blockedBy`, as `GridActor::blockedBy`, so a swimmer clears `kWater`), a search budget
(`maxVisited`, 4096 cells by default, so a walled-off goal costs a bounded search), `avoidActors` (go round standing
solid actors; `ignore` is the walker itself) and `reachAdjacent` (end next to the goal, for walking up to an NPC or a
sign whose cell cannot be entered). Call it when the goal changes, not every update, and follow the path with
`Request`. Tangle Run's enemy AI (`ai.lua`) has its own path search.

`CellsInFacing(from, facing, range)` lists the cells seen looking in a straight line, nearest first, stopping before
the first cell with a flag in `opaque` (`kSolid` by default); `SeesInFacing` asks whether a target is among them.
`HasLineOfSight(a, b)` checks the straight line between any two cells (`LineCells`, Bresenham). The two ends are not
looked at, so a wall can be seen.

## Wandering characters

Add a `grid::Wander` (`grid/wander.hpp`) to a `GridActor` and it ambles about: it stands for a random pause, takes one
step in a random direction, and repeats, without leaving its area. It only asks the actor for steps, so walls, water,
ledges and other actors stop it as they stop anything else.

```cpp
registry.Add<grid::GridActor>(npc, grid::GridActor{.column = 5, .row = 8});
registry.Add<grid::Wander>(npc, grid::Wander{.radius = 2});          // home is the cell it starts on
scheduler.Add(ecs::Phase::Update, grid::WanderSystem);                // before GridActorSystem
```

`radius` is how far it may stray from home (a square, in cells; negative for no limit; `homeColumn`/`homeRow` with
`homeSet` set a home other than the start). `minPause` and `maxPause` are the seconds it stands between steps.
`onlyOn` keeps it on cells with one of the given tile flags (a wild creature in the tall grass) and `avoid` keeps it
off cells with any of them (a villager off the flowerbeds). For any other rule call
`UpdateWanderers(registry, seconds, random, rule)` yourself, where `rule(entity, cell)` returns false for a cell it
may not step onto. Set `Wander::paused` to hold one still during a conversation. `WanderSystem` draws from a
`grid::WanderRandom` resource (seed 1 if you add none), so a seed gives the same walks. A character that has nowhere
allowed to go simply stays and tries again after the next pause.

## Naming the tiles by sprite (`Tileset::sprite`)

`Tileset::source` is a pixel rectangle in the atlas, which only means something once the atlas is packed. A game
that builds its art at run time (a generated tile strip, a sheet added to a `SpriteLibrary`) can put the sprite's
name in `Tileset::sprite` instead, save that in the scene, and call `tilemap::ResolveTilesetSprites(registry,
library, &missing)` after the scene loads (and again if the library changes). Each named tileset gets
`source = library.Region(name)`; tilesets with no name, or whose sprite is missing, keep the `source` they have.
Register a tile strip as one single-frame sprite so the whole strip is the region.
