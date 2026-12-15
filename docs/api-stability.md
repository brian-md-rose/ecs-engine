# API stability and versioning

**Status: draft for review.** Nothing in this file is enforced yet. Section 3 lists code moves
that are only *proposed*; no code has been moved and nothing is marked `[[deprecated]]`.

Games (Critter, Cliff, Atlas, Tangle Run) build on tagged releases. Until now nothing said what a
game may rely on, so each minor release could break one without warning (v0.16 `engine::devui`, v0.19
required scripting and key files, #241 made mutation inside `Each` abort in Release). This document
says what is promised and what happens when a promise has to change.

## 1. What is public

Three tiers. A header, target or option is in exactly one.

| Tier | Promise |
|---|---|
| **Stable** | Source-compatible across minor and patch releases after 1.0. Removed only in a major, after a deprecation period (section 4). Before 1.0, may change in a minor, but always with a CHANGELOG entry. |
| **Provisional** | Public and documented, but still settling. May change in any minor release, even after 1.0, with a CHANGELOG entry. Games that use it accept that. |
| **Internal** | No promise. Can change or vanish in any release, with no notice. |

Source compatibility means: code that compiled and ran correctly keeps doing so. Binary and ABI
compatibility are **not** promised (the engine is a static library built with your project).

### 1.1 CMake targets

| Target | Tier | Notes |
|---|---|---|
| `engine::core` | Stable | ECS, data, input types, draw batching. Links no SDL; CI checks this. |
| `engine::platform` | Stable | Window, renderer, audio, application loop. Links `engine::core`. |
| `engine::scripting` | Provisional | Lua gameplay scripting. `kScriptApiVersion` already versions the Lua side. |
| `engine::devui` | Provisional | Dear ImGui debug tools. |
| `engine::editor` | Provisional | The editor overlay. |
| `engine::warnings`, `engine::lua`, `imgui::*`, `monocypher::*`, `SDL3::*` | Internal | Do not link these directly. A game gets what it needs through the targets above. |
| `engine_pack` (tool) | Provisional | Command-line flags are listed in `docs/asset-packs.md`. |

### 1.2 CMake functions, options and definitions

| Name | Tier | Notes |
|---|---|---|
| `engine_add_pack(...)` | Provisional | Includes `FOLDER`, `OUTPUT`, `KEY_FILE`, `KEY_ID`. |
| `ENGINE_BUILD_PACKER`, `ENGINE_BUILD_SCRIPTING`, `ENGINE_BUILD_DEVUI`, `ENGINE_BUILD_EDITOR` | Stable names, Provisional behaviour | The *names* and the meaning "build this optional target" are stable. What each default is, and which tools they bring along, is not. |
| `ENGINE_SCREENSHOT_DIR` | Stable | |
| `ENGINE_ENABLE_ASSERTS` (defined in Debug) | Stable | |
| `ENGINE_BUILD_GAME`, `ENGINE_BUILD_TESTS`, `ENGINE_BUILD_BENCHMARKS`, `ENGINE_SANITIZE` | Internal | For working on the engine itself. Off when the engine is a dependency. |
| `ENGINE_PACK_KEY_FILE`, `ENGINE_PACK_KEY_ID` | Internal | Options of the *sample game*, not of the engine. See 3.3. |

### 1.3 Headers

Everything under `engine/include/<module>/` is shipped. This is the proposed tier per module. The
**needs your call** rows are where the right answer depends on how Brian wants the engine to grow.

| Module | Tier | Notes |
|---|---|---|
| `ecs/` (registry, world, scheduler, scene, typeregistry, events, commandbuffer, states, lifetime, ...) | Stable | The core promise of the engine. |
| `core/` (clock, fixedtimestep, json, log, random, files, paths, assetsource, assetpack, timecontrol, version, ...) | Stable | Exceptions below. |
| `input/` | Stable | |
| `graphics/` | Stable | `renderer`/`renderer2d`/`window` are Stable as classes. Anything that names SDL types is a bug. |
| `audio/` | Stable | |
| `collision/` | Provisional | New in v0.18. Promote after a release of real use by Cliff and Atlas. |
| `sequence/`, `tilemap/`, `ui/`, `data/`, `save/` | Stable | |
| `application/application.hpp`, `scheduledgame.hpp` | Stable | |
| `application/editorhost.hpp` | Provisional | A seam for `engine::editor`, not for games. |
| `grid/`, `maps/` | **needs your call** | Written for tile games (the monster RPG). General, but young. Suggest Provisional. |
| `content/` (validator, sheetcheck) | **needs your call** | Suggest Provisional. |
| `debug/debugpanel.hpp` | Provisional | |
| `core/sdllog.hpp`, `core/typename.hpp` | Internal *once 3.1 is done* | Today `ecs/componentpool.hpp` (Stable) includes `typename.hpp`, and the sample game mains include `sdllog.hpp`, so treat them as Provisional until those includes are removed. |
| `detail`/`internal` namespaces | Internal | Already present in `ecs/registry.hpp`, `ecs/typeregistry.hpp`, `ecs/states.hpp`, `ecs/scheduler.hpp`, `data/table.hpp`. |

Rules that apply everywhere:

- **Anything in a `detail` namespace is Internal**, even in a Stable header.
- **A type or function is public only if its header is.** Reaching into `src/` is never supported.
- **Behaviour is part of the API** where documented in `docs/`. If a doc says "nothing changes",
  breaking that is a breaking change. Tightening an assert (as in #241) counts: it can turn a program that
  ran into one that aborts.
- **File formats and scripts are public too:** scene/prefab JSON, the `.pak` format version
  (`kPackVersion`), save files, and the Lua API (`kScriptApiVersion`). A change to any of them is
  recorded the same way, and must say whether old files still load.
- **Logged text, `--flags`, and key bindings** are Provisional unless a doc names them.

## 2. Versioning policy

Versions follow [Semantic Versioning](https://semver.org/): `MAJOR.MINOR.PATCH`.

**Patch (x.y.Z).** Bug fixes only. No new public API, no breaking changes. A game can always take the
latest patch of its minor.

**Minor (x.Y.0).** New features. After 1.0, no breaking change to anything Stable.
Provisional and Internal parts may change.

**Major (X.0.0).** Breaking changes to Stable parts are allowed, each with a deprecation period behind it.

**Before 1.0 (now).** A minor release may break anything, as the CHANGELOG already says, but with these
rules so a game is never surprised:

1. Every breaking change gets an entry under **`### Breaking changes for game projects`** in the
   CHANGELOG's release section. The existing v0.19.0 section is the model. It must say *what broke*,
   *who is affected*, and *the one-line fix*.
2. A PR that makes a breaking change says so in its title or description, and adds its CHANGELOG line
   under `[Unreleased]` in the same PR. Review checks for this.
3. Prefer the smaller break. If a change can be made additive (a new overload, a new target, an option that
   defaults to the old behaviour), do that and deprecate the old form.
4. The release PR (see `docs/releasing.md`) lists all breaking changes at the top of its description, so
   they can be read before the tag is pushed.

### What counts as breaking

Breaking (needs an entry): removing or renaming a Stable/Provisional header, type, function, CMake
target, option or file format field; changing a signature or default so existing code stops compiling or
behaves differently; making a build require something new (a new dependency, option or key file); making
a previously tolerated misuse fail (an assert, an abort, a refusal to load).

Not breaking: adding things; fixing a bug that contradicted the docs; changes to Internal items; changes
to the sample game, tests, benchmarks or the editor's UI.

## 3. Proposed moves (not done, awaiting approval)

These are the changes that would make section 1 true. None are applied. Each would be its own PR, in a
minor release with a CHANGELOG entry.

### 3.1 Mark internal headers
- First remove `typename.hpp` from `ecs/componentpool.hpp` and `sdllog.hpp` from the game mains (the engine's own `src/` may keep using them). Then move `core/sdllog.hpp` and `core/typename.hpp` out of the public include path, or add an `internal/`
  folder (`core/internal/typename.hpp`). Check that games and tests don't include them first.
- Add a short header comment to every Provisional header: `// Provisional: may change in a minor release.`
  so the tier is visible where it is read.

### 3.2 `detail` hygiene
- Audit each Stable header for helpers that are public by accident (free functions and templates next to
  the real API) and put them in `detail`. Candidates are found with a search for non-`detail` names that
  no game or test uses; the audit would list them first for approval.

### 3.3 Keep the sample game's needs out of the engine
- `ENGINE_BUILD_SCRIPTING` defaults ON only for the top-level project, because the sample game needs it.
  Proposal: make `ENGINE_BUILD_GAME` turn scripting on itself (or leave the default at OFF and have the
  game's own CMake enable it), so the engine's default never depends on Tangle Run.
- `ENGINE_PACK_KEY_FILE` / `ENGINE_PACK_KEY_ID` live in the game's CMake and are not engine options.
  Document them in `game/` rather than in the engine's option list.
- **Needs your call:** whether Tangle Run should become a separate `examples/` project that consumes the engine
  the way a game does. Strongest guard against sample-game creep, but more work.

### 3.4 Consumer test as the guard
- Extend `tests/consumer` (added in #242) so it includes one header from each Stable module and calls one
  function from each, linked only against the documented targets. Provisional modules get a second, optional
  target that CI builds but whose break is allowed with a CHANGELOG entry. This is step 5 of the 1.0 plan and
  is **not** part of this PR.

### 3.5 Deprecation (after approval)
- See section 4. No `[[deprecated]]` attribute is added by this PR.

## 4. Deprecation process (from the first release after this is accepted)

For anything Stable:

1. In release N, the old form keeps working and gets `[[deprecated("use X instead, removed in vN+1")]]`
   (functions and types), or a `message(DEPRECATION ...)` for CMake names and options. The CHANGELOG has a
   **Deprecated** entry. The engine's own code and the sample game stop using it.
2. In release N+1 (at least one minor later), it may be removed. The CHANGELOG has a **Breaking changes**
   entry that points back to the deprecation.
3. Not deprecated first (allowed, always with a Breaking entry): a Provisional item; a security or
   data-loss fix; a change the old form made impossible to keep (rare, and explained in the entry).

Before 1.0 the same steps are the default, but a minor may skip step 1 if it says so in its Breaking entry.

## 5. Open questions for Brian

1. **Tier for `grid/`, `maps/`, `content/`:** Provisional (suggested), or Stable now?
2. **Sample game:** keep Tangle Run in the repo and just stop it from shaping defaults (3.3, first two
   items), or split it into its own project?
3. **Deprecation period before 1.0:** one release (suggested), or skip until 1.0 is near?
4. **Does the Lua API follow the same rules,** or keep `kScriptApiVersion` as its own number? Suggested: both
   — `kScriptApiVersion` bumps on a Lua-visible break, and that break is also in the CHANGELOG.
