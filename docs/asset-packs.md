# Asset packs

A pack is one file (`assets.pak`) that holds all of a game's assets, so a shipped game is an executable and one data
file instead of a folder of loose images, sounds and scenes. It is a tamper and tidiness measure, not protection: the
files are stored as they are (encryption is a later step), and anyone can write a tool to read the format.

## How the engine reads assets

Every loader (images, sounds, music, scenes, data tables, sprite sheets, the sample game's maps) asks the current
`AssetSource` (`core/assetsource.hpp`) for bytes, a folder listing or a change stamp. The default source reads plain
files. `core::UseAssetPack(pakFile, root, error)` (`core/assetpack.hpp`) makes a pack the source instead: a path under
`root` is looked up in the pack, and anything else does not exist. Nothing falls back to loose files while a pack is in
use. Save files, settings and screenshots are not assets and stay plain files.

## Making a pack

- **From the command line:** `engine_pack <assets folder> <output.pak>`. Every file below the folder goes in under its
  path relative to the folder; the same folder always gives the same bytes.
- **From CMake** (a game that pulls the engine with `FetchContent`):

  ```cmake
  engine_add_pack(game_pack FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/assets
                            OUTPUT $<TARGET_FILE_DIR:game>/assets.pak)
  add_dependencies(game game_pack)
  ```

  It repacks on every build, like a copy step. `engine_pack` needs no SDL; `ENGINE_BUILD_PACKER` (on by default) builds
  it. The sample game does this when configured with `-DENGINE_PACK_GAME_ASSETS=ON`.
- **From the editor:** the Build settings window's *Package* button writes `assets.pak` next to the copied executable
  (tick *Pack assets into assets.pak*, on by default; untick it for an `assets/` folder of copies). The picked scenes
  are the only scenes in the pack. A package has the pack or the folder, never both: packaging replaces whichever the
  last package had.

## Using a pack in a game

At the start of `main`, before anything loads:

```cpp
const std::filesystem::path exeFolder = engine::core::ExecutableDirectory();
if (std::filesystem::exists(exeFolder / "assets.pak"))
{
    std::string error;
    if (!engine::core::UseAssetPack(exeFolder / "assets.pak", exeFolder / "assets", error)) { /* log and stop */ }
}
```

`root` is the folder the game builds its asset paths from (`ExecutableDirectory() / "assets"`), so the rest of the game
needs no change. Without a pack (a development build) the game reads `assets/` as before.

Two things to know when moving a game over:

- A game that opens asset files itself with `std::ifstream` or `std::filesystem` bypasses the pack. Use
  `core::ReadAssetBytes`, `ReadAssetText`, `LoadAssetJson` and `Assets().ListFiles` instead.
- Packs are read from one thread. Load assets on the main thread, or put your own lock around the loaders.

## Format (version 1)

All numbers little-endian. 48-byte header (magic `ECSPAK\x1a\n`, version, header size, flags, key id, index offset and
size, index CRC-32), then the files in path order, then the index (each file's path, offset, size, CRC-32). The index is
the last thing in the file. The full layout is in the comment at the top of `core/assetpack.hpp`. A reader checks the
header, the index and every offset and size before trusting any of it, and each file against its CRC-32 when it is read.
Flags, key id and compression are reserved for encryption and compression later; a pack that sets them is refused.
