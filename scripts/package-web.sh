#!/usr/bin/env bash
# Builds Tangle Run for the browser (WebAssembly, Emscripten) and zips it for itch.io.
#
# Usage: scripts/package-web.sh [--out DIR]
#   --out   output folder (default: build/web-package); the zip is DIR/tangle-run-web.zip
# Needs the Emscripten SDK on the PATH (`source emsdk_env.sh`), cmake and ninja. See docs/web-build.md.
# PACKAGE_CMAKE_ARGS adds extra cmake arguments.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="$root/build/web-package"
while [ $# -gt 0 ]; do
    case "$1" in
        --out) out="$2"; shift 2 ;;
        *) echo "usage: scripts/package-web.sh [--out DIR]" >&2; exit 2 ;;
    esac
done
command -v emcmake >/dev/null || { echo "emcmake not found: run 'source emsdk_env.sh' first" >&2; exit 1; }
command -v zip >/dev/null || { echo "zip not found" >&2; exit 1; }

build="$root/build/web"
# The packer is a desktop tool and isn't built for the web; the game's assets are preloaded from the assets folder.
emcmake cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DENGINE_BUILD_TESTS=OFF \
    -DENGINE_BUILD_BENCHMARKS=OFF -DENGINE_BUILD_GAME=ON -DENGINE_BUILD_PACKER=OFF ${PACKAGE_CMAKE_ARGS:-}
cmake --build "$build" --target game

# itch.io opens index.html from the zip; the page loads game.js, game.wasm and game.data next to it.
rm -rf "$out"
mkdir -p "$out/site"
cp "$build/game/game.html" "$out/site/index.html"
cp "$build/game/game.js" "$build/game/game.wasm" "$build/game/game.data" "$out/site/"
(cd "$out/site" && zip -qr "$out/tangle-run-web.zip" .)
echo "wrote $out/tangle-run-web.zip ($(du -h "$out/tangle-run-web.zip" | cut -f1)); to try it: cd $out/site && python3 -m http.server"
