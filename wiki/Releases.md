# Releases

Semantic Versioning, released as `vX.Y.Z` git tags. While the major version is 0, minor releases may break things. Latest tag: **v0.15.0** (2026-12-08). Details: [CHANGELOG.md](https://github.com/brian-md-rose/ecs-engine/blob/main/CHANGELOG.md), [releasing.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/releasing.md).

| Tag | Date | Headline |
|---|---|---|
| v0.6.0 | 2026-11-19 | type registry and JSON scenes |
| v0.7.0 | 2026-11-19 | optional Dear ImGui overlay, Hierarchy and Inspector |
| v0.8.0 | 2026-11-19 | standalone editor: Play/Stop, Viewport, undo |
| v0.9.0 | 2026-11-24 | Assets, Console, Profiler, Build settings, docking, rotation and scale |
| v0.14.0 | 2026-12-04 | tile maps, grid movement, UTF-8 text and dialogue, saves, sequencer, input actions, data tables, tile-map editor tools, pathfinding, jingle ducking |
| v0.15.0 | 2026-12-08 | editable data tables, content validator, tile count from the tileset, wandering characters, stock font, SpriteLibrary, DrawList, NextState::SetAll |
| v0.16.0 | 2026-12-09 | devui: Dear ImGui overlay and performance widget without the editor (`ENGINE_BUILD_DEVUI`), editor built on it |
| v0.17.0 | 2026-12-11 | alpha in `Color`, text shadow and outline, draw-list triangles, quads and polygons, depth key, flat and outline sprites, `--screenshot-after-updates`, editor Save as prefab and Hidden/Locked tags |

## Cutting a release

1. Run `scripts/collect-changelog.sh x.y.z`: it moves the fragments in `changelog.d/` (and any `[Unreleased]` entries) under a new version heading in `CHANGELOG.md` and updates the compare links.
2. Set `VERSION x.y.z` in the top-level `CMakeLists.txt`.
3. PR, CI green, merge to `main`.
4. Tag the merge commit and push: `git tag -a vx.y.z -m "vx.y.z" && git push origin vx.y.z` (Windows: `scripts/release.bat x.y.z`).
5. The Release workflow checks the tag against `CMakeLists.txt` and creates the GitHub release from the changelog.
