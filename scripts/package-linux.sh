#!/usr/bin/env bash
# Builds Tangle Run for Linux (and the Steam Deck) into one folder plus a .tar.gz you can copy over.
#
# Usage: scripts/package-linux.sh [--key-file FILE] [--key-id N] [--no-encrypt] [--out DIR]
#   --key-file   key for assets.pak; made with `engine_pack --make-key` if the file doesn't exist (default: tangle-run.packkey)
#   --key-id     number that names the key (default 1)
#   --no-encrypt plain, readable assets.pak instead (only for tests)
#   --out        output folder (default: build/linux-package/tangle-run)
# Keep the key file out of git (*.packkey is ignored). Needs the SDL build dependencies listed in
# .github/workflows/ci.yml, cmake and ninja. PACKAGE_CMAKE_ARGS adds extra cmake arguments. See docs/steam-deck.md.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
keyfile="tangle-run.packkey"
keyid=1
encrypt=1
out="$root/build/linux-package/tangle-run"
while [ $# -gt 0 ]; do
    case "$1" in
        --key-file) keyfile="$2"; shift 2 ;;
        --key-id) keyid="$2"; shift 2 ;;
        --no-encrypt) encrypt=0; shift ;;
        --out) out="$2"; shift 2 ;;
        *) echo "usage: scripts/package-linux.sh [--key-file FILE] [--key-id N] [--no-encrypt] [--out DIR]" >&2; exit 2 ;;
    esac
done

build="$root/build/linux-package"
args=(-S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DENGINE_BUILD_TESTS=OFF
      -DENGINE_BUILD_BENCHMARKS=OFF -DENGINE_BUILD_GAME=ON -DENGINE_PACK_GAME_ASSETS=ON -DENGINE_BUILD_PACKER=ON
      ${PACKAGE_CMAKE_ARGS:-})

cmake "${args[@]}"
if [ "$encrypt" = 1 ]; then
    cmake --build "$build" --target engine_pack
    packer="$(find "$build" -name engine_pack -type f | head -n 1)"
    [ -x "$packer" ] || { echo "error: engine_pack was not built" >&2; exit 1; }
    if [ ! -f "$keyfile" ]; then
        "$packer" --make-key "$keyfile"
        echo "made key file $keyfile: back it up and keep it out of git"
    fi
    cmake "${args[@]}" -DENGINE_PACK_KEY_FILE="$(realpath "$keyfile")" -DENGINE_PACK_KEY_ID="$keyid"
else
    # A key from an earlier encrypted run stays in the cmake cache, so clear it.
    cmake "${args[@]}" -UENGINE_PACK_KEY_FILE -UENGINE_PACK_KEY_ID
    echo "warning: --no-encrypt gives a readable assets.pak" >&2
fi
cmake --build "$build" --target game

rm -rf "$out"
mkdir -p "$out"
cp "$build/game/game" "$out/tangle-run"
cp "$build/game/assets.pak" "$out/assets.pak"
cp "$root/LICENSE" "$out/LICENSE"
tar -C "$(dirname "$out")" -czf "$out.tar.gz" "$(basename "$out")"
echo "packaged: $out and $out.tar.gz"
