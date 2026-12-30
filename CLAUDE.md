# CLAUDE.md

Notes for Claude working on ecs-engine.

## Keeping token use down

Everything printed is re-read on every later turn, so keep output small.

- **Quiet output.** Builds: errors and warnings only, e.g.
  `cmake --build --preset debug 2>&1 | grep -E "\): (error|warning)" | head -30`.
  Tests: the summary line plus any failures, e.g. `build/msvc/tests/Debug/engine_core_tests.exe 2>&1 | tail -3`
  (same for `engine_tests.exe`). Git: `git diff --stat` and `git log --oneline -5`; a full diff only for files under review.
- **Read narrowly.** Grep first, then read by line range. Don't `cat` several headers or re-read a file already in the conversation.
- **One session per feature.** After a PR merges, start the next task in a new session.
- **Delegate big, well-defined work** to a Sonnet session with a clear brief; keep Opus for planning and review.

## Project facts (so they needn't be rediscovered)

- Build: `cmake --preset msvc`, then `cmake --build --preset debug` (or `release`).
  Tests: `build/msvc/tests/<Config>/engine_core_tests.exe`, `engine_tests.exe` and `game_tests.exe` (plus `devui_tests.exe` with `-DENGINE_BUILD_DEVUI=ON`, and `editor_tests.exe` when configured with `-DENGINE_BUILD_EDITOR=ON`, which also needs `git submodule update --init thirdparty/imgui`).
  The game: `build/msvc/game/<Config>/game.exe`.
- Format with clang-format:
  `C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-format.exe -i <files>`.
- Python isn't installed; use bash, sed or PowerShell. Files use LF line endings.
- PRs target `main` and merge with merge commits (`gh pr merge --merge --delete-branch`),
  only after CI passes and the user says so.
- When the game is run for a check, confirm the window has focus before sending keys, and
  back up and restore the real save file (`%APPDATA%\ecs-engine\Tangle Run\save.txt`).

## Compiler and platform gotchas

- MSVC 19.51 flags C5246 (missing braces around a nested aggregate): use double braces, e.g. `std::array<T, N>{{...}}`.
  CI's MSVC does not flag it, so check on a local Windows build.
- MSVC `/Wall` rejects a `switch` over `sol::type` (C4061); use `if` chains.
- A function passed to `lua_sethook` needs `extern "C"` (C5039).
- clang-format 18 in the cloud container is not idempotent on this repo. Don't mass-format: format only the files you touched.

## API tiers, changelog and docs

- New engine features start **Provisional**. Add the header to `docs/api-stability.md` and to `PROVISIONAL_FILES`
  (or `PROVISIONAL_DIRS`) in `tests/consumer/CMakeLists.txt`, or the consumer CI job fails.
- Removing or breaking a Stable item needs one release of `[[deprecated]]` first. A Lua-visible break bumps `kScriptApiVersion`.
- Every user-visible change gets a fragment file in `changelog.d/` (`<slug>.<category>.md`, see `changelog.d/README.md`), not an edit to CHANGELOG.md, so PRs never conflict there. The release script folds the fragments into CHANGELOG.md.
- README and `docs/` mention only Tangle Run, never other games made with the engine.
- `plans/*.md` live only in the project folder, not the repo: never link them from repo docs.
- Scripting is off by default; building the game (`ENGINE_BUILD_GAME`) turns it on.

## Cloud sessions and releases

- Threads can't push tags or enable auto-merge. For a release, open the release PR; Brian merges it and runs
  `scripts\release.bat x.y.z`.
- Cloud build recipe (Linux): init the SDL, stb_vorbis and monocypher submodules, then configure with
  `-DENGINE_BUILD_GAME=OFF -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_X11=OFF -DSDL_WAYLAND=OFF`.

## Project agents (`.claude/agents/`)

- **engine-reviewer**: reviews code PRs (not docs) for C5246 braces, order-dependent results, missing API tiers or CHANGELOG entries, and silent Lua errors. Run it before opening or merging a code PR.
- **windows-tester**: builds with the local MSVC, runs the tests, starts Tangle Run with `--screenshot-after-updates` and reads `log.txt`. Run it before each release. Feel, sound and controller play stay with Brian.

## Project skills (`.claude/skills/`)

- **imgui-ui-ux**: rules and review checklist for Dear ImGui work in `editor/` and `devui/`, plus how our panels, docking and overlay input work. Adapted from muhosekerci/imgui-ui-ux-engineering (MIT, licence in the skill folder).
