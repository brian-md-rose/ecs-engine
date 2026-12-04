# Maps, tiles and dialogue

Building blocks for tile-based and RPG-style games. All in `engine::core`.

## Tile maps ([docs/tilemap.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/tilemap.md))

- `Tileset`: a picture of equal tiles, tile size as data, per-tile flags (solid, water, one-way, your own).
- `TileLayer`: a whole layer in one array with its own draw layer. `DrawBatch` draws only visible cells; `CellFlags` reads flags.
- `YSort` / `TileLayer::ySort` order things by bottom edge.

## Grid movement

`grid::GridActor`: one cell per request, facing, walk/run speed, blocked by solid/water tiles, ledges, map edge and other actors, with bump and arrival reporting. `GridActorAnimations` picks an idle/walk/run clip by facing.

## Camera

`FollowCamera` keeps the view on a point inside world bounds, centres small maps, optionally smooths, rounds to whole pixels.

## Text and dialogue ([docs/dialogue.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/dialogue.md))

- UTF-8 text; fonts keyed by code point (Latin with accents, Greek, Cyrillic) ([pixel sheets](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/pixel-sheets.md)).
- Markup: `{c:RRGGBB}...{/c}`, `{p:secs}`, `{pg}`, `{{`.
- `ui::Dialogue`: paginates, typewriter reveal, skip, page turn on confirm.
- `ui::ChoiceMenu`: one or more columns, wrapping, disabled choices.

## Maze format

Tangle Run's mazes are scenes; the older text format still imports. See [maze-format.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/maze-format.md).
