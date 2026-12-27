# Steam Deck and Linux

Tangle Run builds natively for Linux, and a Steam Deck (SteamOS, x86-64) runs that build. There is no Steamworks
integration: this makes a plain game folder you copy over.

## Build the package

On a Linux machine with cmake, ninja and the SDL build dependencies (the apt list is in
`.github/workflows/ci.yml`):

```bash
scripts/package-linux.sh
```

This builds a Release game with an encrypted `assets.pak`, then writes `build/linux-package/tangle-run/`
(`tangle-run`, `assets.pak`, `LICENSE`) and `tangle-run.tar.gz` beside it. The first run makes a key file,
`tangle-run.packkey`; keep it out of git and keep a copy, since a new key makes older packs unreadable
([asset packs](asset-packs.md)). Options: `--key-file`, `--key-id`, `--out`, and `--no-encrypt` for a readable pack
(tests only). `PACKAGE_CMAKE_ARGS` adds cmake arguments.

CI runs the script and starts the packed game with SDL's dummy drivers, so a broken Linux build or pack fails a pull
request.

## Try it on the Deck

1. Copy and unpack `tangle-run.tar.gz` (a USB stick, `scp`, or Syncthing).
2. **Desktop Mode:** open a terminal in the folder and run `./tangle-run`.
3. **Game Mode:** in Steam (Desktop Mode) choose *Add a Non-Steam Game*, pick `tangle-run`, then switch back to Game
   Mode and launch it. Steam Input's default gamepad layout works with the game's pad support.

The build is made on a normal Linux distribution, so it needs a recent glibc; SteamOS is current enough. Saves and
the log are in `~/.local/share/ecs-engine/Tangle Run/`. The game's logical size is 640 x 360; on the Deck's 1280 x 800
screen it scales 2x with bars above and below.

## Checked and unchecked

Checked in CI: the Linux build, the tests, the packed game starting and rendering a frame. Not checked yet, and
needing a real Deck: gamepad play and prompts (the Deck's pad shows Steam Deck labels), sound, text size at 800p,
sleep and wake, frame rate.

## No Linux machine?

Each CI run of a pull request (and of `main`) uploads `tangle-run-linux`, the `tar.gz` from the `linux-package` job
(GitHub, *Actions*, the run, *Artifacts*; kept 14 days). It uses a key made for that run, so it is for trying the game
only. On Windows, WSL (`wsl --install`, then the steps above inside Ubuntu) is the other route. A shipped game builds
its own package from its own repo with its own key.
