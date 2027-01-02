# API stability and versioning

**Status: accepted.** Section 3 lists the code moves; group A was moved, with
old-name forwarders for one release; they were removed in v0.22.0 (section 3.2). Section 4 is the deprecation process.

Games build on tagged releases. Until now nothing said what a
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
Everything under `engine/include/<module>/` is shipped. Tiers per module are below; `grid/`, `maps/` and `content/` were decided Provisional on 2026-12-15.

| Module | Tier | Notes |
|---|---|---|
| `ecs/` (registry, world, scheduler, scene, typeregistry, events, commandbuffer, states, lifetime, ...) | Stable | The core promise of the engine. |
| `core/` (clock, fixedtimestep, json, log, random, files, paths, assetsource, assetpack, timecontrol, version, ...) | Stable | Exceptions below. |
| `input/` | Stable | |
| `graphics/` | Stable | `renderer`/`renderer2d`/`window` are Stable as classes. Anything that names SDL types is a bug. New after v0.23 and Provisional inside it: `Shape::blend`, `Sprite::blend` (see `graphics/blend.hpp`); `TextureFilter` and the filter argument of `Renderer::CreateTexture`, `DrawList::AddTexturedQuad` and `QuadTexture` (textured quads with free corners from a game's own texture). |
| `audio/` | Stable | New after v0.20 and Provisional inside it: `Bus::Voice`, `AudioDevice::FadeBusVolume`/`IsBusFading`, `PlayOptions::maxInstances`/`cooldownSeconds`/`limitKey`, `PlayCounters::limited`, `UnderInstanceLimit`, `CooldownTracker`, `StepToward`. After v0.21, also Provisional: `PlayOptions::loop`, `VoiceHandle`, the `VoiceHandle` that `AudioDevice::Play` now returns (source compatible: ignoring it still works), `StopVoice`, `FadeVoice`, `IsVoicePlaying`, `LoopCopiesToQueue`, and WAV files for `PlayMusic`. |
| `collision/` | Provisional | New in v0.18. Promote after a release of real use in games. |
| `ecs/particles.hpp` | Provisional | New after v0.20. Particle emitter and system; `ParticleEmitter::blend` is newer still; promote after a game has used it. |
| `ecs/lightingsystem.hpp` | Provisional | New after v0.23. `LightingSystem`; goes with `graphics/light.hpp`. |
| `graphics/light.hpp` | Provisional | New after v0.23. `Light`, `Lighting`, `Renderer2D::Lighting()`; promote after a game has used it. |
| `graphics/blend.hpp` | Provisional | New after v0.23. `BlendMode` (Alpha, Additive) on shapes, sprites and particles; promote after a game has used it. |
| `ecs/prefabpart.hpp` | Provisional | New after v0.24. `PrefabPart`, the number that matches an entity of a prefab copy to the prefab; used by the editor's copy updating. |
| `PrefabInstance::base` (in `ecs/prefabinstance.hpp`) | Provisional | New after v0.24. Which version of the prefab a copy was last updated to; the rest of the header stays Stable. |
| `ecs::WouldMakeParentLoop` (in `ecs/hierarchy.hpp`) | Provisional | New after v0.26. Whether a new `Parent` link would put an entity under itself; the scripting module and the editor use it. The rest of the header stays Stable. |
| `data/localization.hpp` | Provisional | New after v0.20. String tables and language switching; the rest of `data/` stays Stable. Promote after a game has used it. |
| `graphics/animator.hpp` | Provisional | New after v0.20. State graph over animation clips; promote after a game has used it. |
| `graphics/animatorgraphfile.hpp` | Provisional | New after v0.21. JSON animator graphs (with any-state transitions); promote with `animator.hpp`. |
| `graphics/camerashake.hpp` | Provisional | New after v0.20. Promote after a game has used it. |
| `graphics/camerazones.hpp` | Provisional | New after v0.20. Rooms and room transitions; promote after a game has used it. |
| `save/worldstate.hpp` | Provisional | New after v0.21. `WorldState`: flags and per-room changes across unloads. |
| `maps/portals.hpp` | Provisional | New after v0.21. Free-movement doors (`Portal`, `FreeSpawn`). |
| `graphics/roomzone.hpp` | Provisional | New after v0.21. `RoomZone` component and `BuildCameraZones`. |
| `input/textfield.hpp` | Provisional | New after v0.25. `TextField`: typing and repeating Backspace on one line of text; the rest of `input/` stays Stable. |
| `sequence/`, `tilemap/`, `ui/`, `data/`, `save/` | Stable | |
| `application/application.hpp`, `scheduledgame.hpp` | Stable | |
| `application/editorhost.hpp` | Provisional | A seam for `engine::editor`, not for games. |
| `grid/`, `maps/` | Provisional | Written for tile games. General, but young. |
| `content/` (validator, sheetcheck) | Provisional | | |
| `debug/debugpanel.hpp` | Provisional | |
| `core/internal/typename.hpp` | Internal | Moved here from `core/typename.hpp` (the forwarding header was removed in v0.22.0). Stable headers may include it; the name inside is what is Internal. |
| `core/sdllog.hpp` | Provisional | Documented in `core/log.hpp` and called by the sample game mains, so not Internal. |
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
- **Done (v0.20 work):** `core/typename.hpp` moved to `core/internal/typename.hpp` (`ecs/componentpool.hpp` includes the new path, and the old header forwarded for one release, removed in v0.22.0). `core/sdllog.hpp` stays where it is and is Provisional, because the game mains use it as documented, so there was nothing to remove. Every Provisional header now starts with `// Provisional: may change in a minor release.`

### 3.2 `detail` hygiene (group A done)

How the list was made: for the 91 Stable headers, every namespace-level type, function and constant (432
names) was searched for in `game/`, `editor/`, `devui/`, `scripting/`, `tools/` and `docs/`. 126 names appear in
none of them. Those were sorted by hand into the three groups below. "Used by games" is only a hint: a
public API is allowed to have no user yet.

**A. Proposed: move to `detail` (or into a `.cpp`), because they are plumbing for the engine's own code or tests.**
Each is used only by `engine/src/` and tests.

| Header | Names |
|---|---|
| `audio/mixing.hpp` | `ClampVolume`, `FadeGain`, `PitchRatio`, `Crossfade`, `CrossfadeGains`, `VoiceState`, `kBusCount` (the mixer maths; `PlayCounters` and `DuckSettings` stay public) |
| `core/assetpack.hpp` | `Crc32`, `IsValidPackPath`, `PackPathOf`, `kPackHeaderBytes`, `kPackMaxEntries`, `kPackMaxPathBytes`, `kPackSealOverhead`, `kPackFlagEncrypted` (the format's internals; `kPackVersion` and the pack API stay) |
| `core/assert.hpp` | `ReportAssertFailure` (macro plumbing) |
| `core/timecontrol.hpp` | `ApplyTimeRequest`, `FillTimeInfo` (called by `Application`) |
| `core/frametimings.hpp` | `FormatSummary`, `FrameCsvHeader`, `FrameCsvRow`, `BenchArgs` (called by `Application`) |
| `graphics/ancestry.hpp` | `Ancestry`, `Intersect`, `ResolveAncestry` (render-order internals) |
| `graphics/display.hpp` | `FrameDelaySeconds`, `NormalizeResolutions`, `PresentationRect` (window plumbing) |
| `graphics/atlas.hpp` | `SilhouetteOf`, `OutlineOf`, `kAtlasWidth` (the renderer makes these itself) |
| `ecs/componentpool.hpp` | `AddAddHook` |

**Group A was moved (Brian approved on 2026-12-16)**, as `engine::<module>::detail::<name>`, with `[[deprecated]]`
forwarders in the old place for one release (removed in v0.22.0). Five names stayed public on purpose, because they appear in a Stable
signature or are class members, so moving them would put an Internal name in public code:
`audio::VoiceState` (in `ChooseVoice` and `PlayCounters::Record`), `audio::kBusCount` (sizes
`AudioDevice::busVolumes`), `core::BenchArgs` (the argument of `Application::SetBenchArgs`),
`graphics::PresentationRect` (returned by `Presentation()`), and `ecs::IComponentPool::AddAddHook` (a member, called
by `Registry`). Group C stays public, as decided.

**B. Proposed: keep public.** Not used by the sample game, but plausible things for a game or tool to want, or they
describe a documented format.
`core/utf8.hpp` (all), `core/savedata.hpp` `ParseSaveData`, `core/log.hpp` `LogAt` / `LogIsActive`, `core/assert.hpp`
`SetAssertHandler`, `ecs/scene.hpp` `kSceneFormat`, `save/save.hpp` `kSaveFormat` / `SlotInfo`, `input/gamepad.hpp`
`ApplyDeadzone` / `ApplyTriggerDeadzone` / `Stick`, `graphics/imagefile.hpp` (all), `graphics/pixelsheet.hpp`,
`graphics/screenshot.hpp`, `ecs/lifetime.hpp`, `graphics/camerafollow.hpp`, `graphics/interpolation.hpp`,
`audio/soundfile.hpp`, `core/assetsource.hpp`, and the `ui/` and `tilemap/` types.

**C. Your call.** Text-layout helpers that games could use for their own text, but nothing does yet:
`graphics/font.hpp` (`GlyphQuad`, `LayoutText`, `TextHeight`), `graphics/textmarkup.hpp` (`ColorAt`, `ColorSpan`,
`ColoredGlyphQuad`, `LayoutMarkupText`, `MarkupText`, `SliceMarkup`, `TextPause`, `ToMarkupSource`),
`graphics/stockfont.hpp` constants, `ui/dialogue.hpp` (`DialoguePage`, `PaginateMarkup`, `Typewriter`),
`graphics/drawbatch.hpp` `Vertex`, `data/table.hpp` `ColumnKindName` / `ColumnOptions`, `ecs/typeregistry.hpp`
`TypeBuilder`, `ecs/registry.hpp` `Exclude`. Suggested default: keep public (Stable) until a release has gone by
with no user, then reconsider.

Moving a name in group A follows section 4: for one release the old name stays as a `[[deprecated]]` alias or
wrapper in the old place, then goes. Names that are only constants or tests-only helpers can move without an
alias, since nothing outside the engine uses them (the CHANGELOG still says so). Each header would be one commit.

### 3.3 Keep the sample game's needs out of the engine
- **Done:** `ENGINE_BUILD_SCRIPTING` is OFF by default everywhere (Brian, 2026-12-16), and the game's own CMake (`ENGINE_BUILD_GAME`) switches it on, so the engine's defaults no longer depend on Tangle Run.
- `ENGINE_PACK_KEY_FILE` / `ENGINE_PACK_KEY_ID` live in the game's CMake and are not engine options.
  Document them in `game/` rather than in the engine's option list.
- Decided: Tangle Run stays in this repo (Brian, 2026-12-15); the two items above are how it is kept from shaping engine defaults.

### 3.4 Consumer test as the guard (done)
- `tests/consumer` now compiles every public header on its own against the documented targets: Stable headers must build (CI fails otherwise), Provisional headers are checked in a separate CI step that may fail without failing the job, and `core/internal/` is skipped. A new header is picked up automatically (module lists are in `tests/consumer/CMakeLists.txt`).

### 3.5 Deprecation (after approval)
- See section 4. Group A (3.2) carried `[[deprecated]]` forwarders for one release; they were removed in v0.22.0.

## 4. Deprecation process (from the first release after this is accepted)

For anything Stable:

1. In release N, the old form keeps working and gets `[[deprecated("use X instead, removed in vN+1")]]`
   (functions and types), or a `message(DEPRECATION ...)` for CMake names and options. The CHANGELOG has a
   **Deprecated** entry. The engine's own code and the sample game stop using it.
2. In release N+1 (at least one minor later), it may be removed. The CHANGELOG has a **Breaking changes**
   entry that points back to the deprecation.
3. Not deprecated first (allowed, always with a Breaking entry): a Provisional item; a security or
   data-loss fix; a change the old form made impossible to keep (rare, and explained in the entry).

The one-release deprecation applies before 1.0 too (decided 2026-12-15). A minor may skip step 1 only if its Breaking entry says so and why.

## 5. Decisions (Brian, 2026-12-15)

1. `grid/`, `maps/` and `content/` are **Provisional**.
2. Tangle Run **stays in the repo**; it must not shape engine defaults (3.3).
3. **Deprecate for one release before removing, starting now**, not only near 1.0 (section 4). Chosen on the
   recommendation that it builds the habit while the cost is small, and games already
   depend on releases.
4. **The Lua API follows the same rules**: `kScriptApiVersion` bumps on a Lua-visible break, and the break is
   also in the CHANGELOG.
