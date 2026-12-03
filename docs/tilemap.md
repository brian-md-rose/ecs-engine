# Tile maps

`engine::tilemap` (in `engine::core`) holds a map as a few big arrays instead of one entity per tile. Use it for
top-down tile games; a game whose tiles are individual objects (Tangle Run's maze) can keep entities.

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

To paint a layer, give the editor `TileLayerTool(tileCount)` as `EditorGameConfig::gridTool`
(`editor/tilelayertool.hpp`). The Viewport then offers the brush, line, rectangle, fill, copy and stamp tools on the
first layer (or the one a callback picks). The palette lists tile numbers for now; a picture palette and a layer
list come with the editor work for tile maps.
