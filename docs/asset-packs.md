# Asset packs

A pack is one file (`assets.pak`) that holds all of a game's assets, so a shipped game is an executable and one data
file instead of a folder of loose images, sounds and scenes. A pack can be encrypted (see below), which hides the file
names and contents and catches any change to the pack. That is a deterrent, not strong protection: the key has to be in
the game's executable for the game to open the pack, so a determined person can find it.

## How the engine reads assets

Every loader (images, sounds, music, scenes, data tables, sprite sheets, the sample game's maps) asks the current
`AssetSource` (`core/assetsource.hpp`) for bytes, a folder listing or a change stamp. The default source reads plain
files. `core::UseAssetPack(pakFile, root, error)` (`core/assetpack.hpp`) makes a pack the source instead: a path under
`root` is looked up in the pack, and anything else does not exist. Nothing falls back to loose files while a pack is in
use. Save files, settings and screenshots are not assets and stay plain files.

## Making a pack

- **From the command line:** `engine_pack <assets folder> <output.pak>` (on Windows, `scripts\pack-assets.bat` finds the built tool and fills in the defaults). Every file below the folder goes in under its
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
Compression is reserved for later; a pack that sets it is refused. Flags bit 0 means encrypted (below).

## Encrypting a pack

An encrypted pack shows only noise in a text editor, and the engine refuses one that has been changed. It needs a key
that **you generate**; the engine has no built-in key. A plain pack (`engine_pack --no-encrypt`, or Build settings with
**Encrypt assets.pak** unticked) is readable in a text editor.

1. Make a key file once: `engine_pack --make-key game.packkey` (64 hexadecimal digits; it won't overwrite a file).
   Keep it secret and out of git (`*.packkey` is ignored; the sample game also passes it to the compiler, so it shows up in the CMake cache, `compile_commands.json` and verbose build logs: don't publish those). Lose it and you can't repack the same game.
2. Pack with it: `engine_pack --key game.packkey --key-id 1 assets assets.pak` (`engine_pack` makes you choose a key or
   `--no-encrypt`), or `KEY_FILE` and `KEY_ID` in `engine_add_pack`, or the editor's Build settings: **Encrypt assets.pak**
   is on by default and needs a **Key file**; **Generate key** makes one next to the editor's settings and fills the box. The key id is a number that names
   the key (1 or more); raise it when you change the key.
3. Build the game with the same key: `-DENGINE_PACK_GAME_ASSETS=ON -DENGINE_PACK_KEY_FILE=game.packkey
   -DENGINE_PACK_KEY_ID=1` for the sample game. In your own game pass the key to `UseAssetPack(pak, root, error, &key)`
   (`core::ReadPackKeyFile` or `core::ParsePackKey` make a `PackKey`).

How it works: the index (with every file name) and each file are sealed with XChaCha20-Poly1305 from the vendored
Monocypher (`thirdparty/monocypher`), 40 bytes added per piece. A file is bound to its path, so a sealed file copied
under another name fails to open, and the header can't be altered. The same files and key give the same bytes. A game
**with** a key opens only packs sealed with that key and id, and refuses a plain pack, so nobody can swap one in.
If your game keeps its own files beside `assets/` (a `data/` folder), pass `looseOutsideRoot = true` as the last argument of `UseAssetPack`: paths outside the root then read as plain files, while everything under the root still comes from the pack alone. Or pack both folders.

`UseAssetPack` with no key opens only plain packs. The editor's packaged game is a build you made, so build it with the
same key (`-DENGINE_PACK_KEY_FILE`) or it refuses the encrypted pack. Tamper detection, not signatures: someone who has the key can make a pack the
game accepts, and a user can still edit the executable itself. Signed packs are a possible later step.
