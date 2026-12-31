# Game assets

Everything the game loads at run time. The build copies this folder next to the game
executable (the `game_assets` target in `game/CMakeLists.txt`), and the game looks for it there
with `engine::core::ExecutableDirectory()`, so it runs the same from Visual Studio, the build
folder or anywhere else.

The copy adds and overwrites files but never deletes them: after removing or renaming an asset,
delete the stale copy from the build folder (or rebuild from clean).

## music/

`theme.ogg` is the looping music (Ogg Vorbis, played by `MusicSystem` on the music bus, `kMusicFile` in `sounds.hpp`). It is
an original chiptune loop of four chords, eight bars. Without the file the game just runs without music.

## scenes/

JSON scene files that lay out the screens: `title`, `help`, `options`, `nameentry`, `leveltransition`, `pause` and `uidemo`.
The game loads every `.json` here at start-up and a broken file stops it. `SpawnScene` (`game/src/scenes.cpp`) puts a screen's
file into the world when the screen opens. Open and edit them in `tangle_run_editor`. See [docs/screens.md](../../docs/screens.md)
and [docs/scenes.md](../../docs/scenes.md).

## Other files

`levels.txt` is the difficulty table ([difficulty.md](../../docs/difficulty.md)), `scenes/` holds the screens and the maze (`level1.json`)
([maze-format.md](../../docs/maze-format.md)) and `sprites/` the sprite and font sheets ([pixel-sheets.md](../../docs/pixel-sheets.md)).

## data/

`effects.json` and `pickups.json` are data tables ([docs/data-tables.md](../../docs/data-tables.md)), edited in the
editor's **Data tables** panel in `tangle_run_editor` (Panels menu). The game reads the points for the `pellet`,
`power_pellet` and `fruit` rows of `pickups.json` at startup, and the help screen shows the first two. It won't start
if the tables have a mistake or one of those rows is missing; `effects.json` and the `effect` column change no
gameplay yet. The game reads them when it starts, and the editor's Play reads them again from the source folder the
panel saves to, so an edit shows the next time you press Play. The schemas are in `game/include/pickups.hpp`.
