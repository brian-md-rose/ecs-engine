# Collision shapes and overlap queries

This first part has the shapes, the tests between them, layer masks, a swept box test, and a direct pair query. A grid broad phase, a `Collider` component and tile shapes come in later parts.

Everything is in `engine::collision` (headers `collision/shapes.hpp` and `collision/pairs.hpp`). It is pure maths: no SDL, no ECS. Touching edges never count as overlap.

## Shapes

- `Box{x, y, w, h}`: top-left corner and size, y down, like `Transform::position`.
- `Circle{x, y, radius}`: centre and radius.
- `Shape`: either kind, so one list can hold both (`Shape::OfBox`, `Shape::OfCircle`). `BoundsOf` gives the box round a shape.
- `Overlaps(a, b)` for box and box, circle and circle, and box and circle in either order, and for two `Shape`s.

## Layers

`LayerMask` is 32 bits, one per layer; `Layer(n)` gives the mask for layer `n`. A query names the layers it wants. Player shots hit enemies only and enemy bullets hit the player only by giving them different layers.

## Swept box test

`Sweep(moving, dx, dy, target)` moves a box along a path and returns the first contact: `hit`, `time` (0 to 1 along the move) and the side hit as `normalX`/`normalY` (the normal points out of the target: landing on a floor gives `normalY = -1`). Because it tests the whole path, a fast body cannot tunnel through a thin wall. A box resting on a floor and pushed into it hits at time 0; one sliding along it, or moving away, does not hit. A box already overlapping the target hits at time 0 with a zero normal.

## Segment against a box

`SegmentVsBox(x0, y0, x1, y1, box)` says whether a line segment passes through the inside of a box, and how far along it (`time`, 0 to 1) it first does. Like `Overlaps`, a touch is not a hit: a segment that only ends on an edge or corner, or runs along an edge, misses. One wholly inside hits at time 0, and a zero-length segment is a point. Use it for sight lines, ropes and hit-scan shots; it takes no scene, so loop over the boxes you care about.

## Pair queries

`Item{shape, layer, id}` is one collider: its shape, its layer bit and the caller's own id (an entity id or a slot).

- `ForEachOverlapWith(items, shape, mask, stats, hit)`: every item on a layer in `mask` that overlaps `shape`.
- `ForEachOverlap(items, maskA, maskB, stats, hit)`: every overlapping pair with the first on a layer in `maskA` and the second in `maskB`. No allocation.

These test items directly. That is the fastest way when one side is small: Measured: the player against 10k bullets at 0.09 ms this way, against 0.41 ms with a grid rebuilt each update. For many against many a grid wins (0.24 ms against 1.05 ms), and that comes in the next part with the same contract.

### Order of pairs

Items are visited in list order, with the A side outermost, so the pairs come out in the same order on every run. When the two masks share a layer, a pair inside it is reported once, the earlier item first. Games that add up floating-point results over the pairs should rely on this order (Atlas sorts pairs for the same reason).

`QueryStats` counts the shape tests made and how many overlapped.

## Grid broad phase

`UniformGrid` (`collision/grid.hpp`) is for many against many. Each update: `Configure` once for the play area and a cell size (a few times a typical collider), then `Clear()`, `Insert()` every item, `Build()`, and query with `ForEachOverlap(maskA, maskB, stats, hit)` or `ForEachOverlapWith(shape, mask, stats, hit)`. It has the same contract as the direct queries, **including the order of reports**, so a game can switch between them without its results changing (the tests check the grid against the direct version on a few hundred mixed shapes). Items outside the area are clamped to the edge cells and still found; odd coordinates (NaN, infinity) cannot break it. After warm-up nothing allocates. A hit callback must not query the same grid.

**Size the area to the play field.** `Build` clears every cell each update, so a cell size that gives millions of cells costs time and memory even with few items (a side is capped at 2048 cells). A shape that covers many cells is listed in each of them, so very large shapes cost more to build.

**Which to use:** the grid pays for its rebuild only when both sides are large. Measured: a swarm (many against many) at 0.24 ms with the grid against 1.05 ms directly, and the player against 10k bullets at 0.09 ms directly against 0.41 ms with a grid. Put the small group in `maskA`.

## The Collider component

`Collider` (`collision/colliders.hpp`, registered as "Collider", so scenes, prefabs and the editor Inspector can hold it) puts a shape on an entity with a `Transform`: `kind` (Box or Circle), `offsetX`/`offsetY` from the Transform position, `width`/`height` for a box, `radius` for a circle (centred on the offset), and `layer` (0 to 31, clamped). **The Transform's rotation and scale are not applied**: a collider is the size you give it, so a stretched or turned sprite keeps the same hit shape.

`ColliderSet` is a per-update snapshot. After movement: `set.Collect(registry)`, then `set.ForEachOverlap(maskA, maskB, stats, hit)` and `set.ForEachOverlapWith(shape, mask, stats, hit)`, which call back with entities. For the grid, `Configure` and `Clear` a `UniformGrid`, then `set.FillGrid(grid)`; `set.EntityOf(item)` maps the grid's items back to entities. `Collect` reuses its storage, so it allocates nothing after warm-up.

Items come in the registry's iteration order, which shifts as entities are created and destroyed. When the order of reported pairs must not depend on that (replays, state hashes), call `set.SortByEntity()` after `Collect`.

## Tile shapes

`collision/tileshapes.hpp` has the collision shapes of map tiles for side-on movement, in whole pixels (`PixelBox`): `Shapes::Solid()` (a block), `Shapes::TopOnly()` (stood on from above, passed through from below and the sides), and `Shapes::Slope(left, right)` (solid under a straight line, heights in pixels up from the tile bottom: `Slope(0, 16)` is a 45 degree rise, `Slope(0, 8)` and `Slope(8, 16)` are the two halves of a 2:1 rise, and the heights meet across the join). `SolidHeight` gives the solid pixels of a column, measured at the column's middle and rounded half up so a falling slope is the mirror of a rising one.

`TileGrid` holds the shapes. `Overlaps(box)` is true for any solid pixel (blocks and slopes) or past the left or right edge, which is wall at every height; above and below the grid is open. `TopOnlyUnder(box)` tells a box resting on a tile boundary that a platform is under it.

**Where shapes come from:** `Tileset::shapes` holds one packed number per tile (`PackShape`: kind in bits 0 to 7, slope left height in 8 to 15, right in 16 to 23; 0 is no shape), saved in scenes next to `flags`. `BuildTileGrid(registry, grid)` reads the map (the layers with `properties` on) into a `TileGrid`; a tile with no shape but the `kSolid` flag is a full block, so existing maps work unchanged, and a cell takes the strongest shape of its layers. Tiles must be square. Editing shapes in the editor palette is still raw numbers in the Tileset fields; a proper picker is a later step.

## Moving through tiles

`collision/mover.hpp` moves a `Body` (a `PixelBox` plus the fraction of a pixel not yet moved on each axis) one whole pixel at a time, so a fast body cannot tunnel through a thin wall. `MoveX` and `MoveY` take a distance in pixels, stop at the first thing in the way and return `Contacts` (which sides were blocked; `down` is also set when the body ends up resting). A `Scene` is the `TileGrid`, a span of `Solid`s (a box, optionally one-way) and an optional solid to ignore. No gravity or friction: a game adds those and passes the step in.

`MoveOptions`: `dropThrough` falls through one-way tiles and solids this update; `stepUp` climbs that many pixels on a horizontal move (1 is enough for 45 degree slopes and 1 pixel steps); `snapDown` follows ground that falls away after a horizontal move from the ground (downhill slopes), so the body does not skip down the slope. `cornerSlip` (0 = off) helps a body that is rising with its head just catching a ceiling corner: instead of stopping, `MoveY` slides it sideways by the fewest pixels, up to that many, that let it keep rising, and `cornerSlipFirst` (-1 left, otherwise right) picks the side tried first at each distance. It moves a pixel at a time, so it never hops over a thin wall, and note that `MoveY` can then change `body.box.x`; `Contacts` does not report it. `BlockedBelow` tells whether the body is standing on something.

`MoveSolid(solid, dx, dy, bodies, scene, crushed)` moves a platform or door by whole pixels, x then y. Bodies standing exactly on top of it (`RidesOn`) are carried first; bodies in its way are pushed along the move; a body that cannot get out of the way is left overlapping and its index is added to `crushed`. One-way solids carry riders but never push.

## Not here yet

Nothing from the Release A collision list; what is left of Release A is benchmarks, counters and the Lifetime component.

Gravity, drag and bounce for entities are in [physics.md](physics.md).
