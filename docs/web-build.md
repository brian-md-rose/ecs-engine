# Web build (itch.io)

Tangle Run runs in a browser as a WebAssembly build made with [Emscripten](https://emscripten.org/). itch.io plays it
as an HTML5 game from one zip. The web build is **Provisional**: it's new, and the target is the sample game; other
games can follow the same recipe.

## Build and try it

1. Install the Emscripten SDK and run `source emsdk_env.sh` (CI uses 7.0.5).
2. `scripts/package-web.sh` configures with `emcmake`, builds, and writes `build/web-package/tangle-run-web.zip`.
3. To try it locally, serve the folder (browsers won't run it from `file://`):
   `cd build/web-package/site && python3 -m http.server`, then open `http://localhost:8000`.

Pass extra CMake arguments in `PACKAGE_CMAKE_ARGS`.

## Upload to itch.io

Create a project with kind of project **HTML**, upload `tangle-run-web.zip`, tick **This file will be played in the
browser**, and set the viewport to about 1280 x 720 (or "click to launch in fullscreen"). `index.html` is at the root of
the zip, as itch.io needs. The game scales to the page and keeps its aspect ratio.

## What differs from the desktop build

- **The loop.** A web page can't wait in a `while` loop, so `Application::Run` hands one frame at a time to the browser
  (`emscripten_set_main_loop_arg`, paced by `requestAnimationFrame`) and doesn't return. The frame's state lives on
  the heap, and a game's `main` must keep its `Application` and game alive (the sample uses `static` locals; see
  `game/src/main.cpp`). The desktop loop is the same code in a plain `while`.
- **Exceptions** use WebAssembly's native support (`-fwasm-exceptions`).
- **Assets** are preloaded into the browser's memory file system at `/assets` (`game.data`); there's no `assets.pak`
  step, and the packer isn't built.
- **Saves and settings** live in the browser's IndexedDB (SDL mounts it at `/persistent`). They belong to the site, so
  clearing the browser's data removes them.
- **Sound** starts after the player's first key press or click, because browsers block audio before that.
- **No frame cap or delay**: the browser paces frames, so the display `vsync` and `frameCap` settings don't apply.
- No threads, so no special server headers are needed.
- The editor, devui and benchmark tools are desktop only.

## Known limits

Tested in headless Chromium (software rendering): it starts, draws and runs the Lua enemy AI. Real-browser speed, touch
input, gamepads and the Safari and Firefox audio paths haven't been checked.
