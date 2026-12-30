# Changelog

All notable changes to the engine are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/). While the major version is 0, minor releases
may contain breaking changes.

To cut a release, see [docs/releasing.md](docs/releasing.md). New entries go in `changelog.d/` as small
fragment files (see [changelog.d/README.md](changelog.d/README.md)); the release script folds them in below.

## [Unreleased]

## [0.26.0] - 2026-12-30

### Added
- **Text field editing** (`input::TextField`, Provisional): one line of text with a byte limit, typing from `Input::typed`, whole-character Backspace with key repeat, no drawing.
- **`Ease::Smooth`** (smoothstep, `3t^2 - 2t^3`) in `sequence/easing.hpp`, also available as `"Smooth"` in Lua `Tween`. Added after the existing eases, so their values do not change.
- **`input::PadTriggerLabel(family, axis)`**: the label for a trigger (`LT`/`RT`, `L2`/`R2`, `ZL`/`ZR`), which `PadButtonLabel` has no entry for.
- **Segment against box test** (`collision::SegmentVsBox`, Provisional): whether a line segment passes through the inside of a box and how far along it first does. A touch of an edge or corner is not a hit, like `Overlaps`.
- **Corner slip for rising bodies** (`collision::MoveOptions::cornerSlip`, `cornerSlipFirst`, Provisional): `MoveY` can slide a rising body whose head catches a ceiling corner sideways by the fewest pixels that let it keep rising. Off by default (0), so existing callers move as before.
- **Textured quads with free corners from your own texture** (Provisional): `DrawList::AddTexturedQuad(QuadTexture, corners, source, tint, layer, depth)` draws part of a texture the game made, with its four corners placed freely, sorted by layer and depth with everything else. `DrawBatch::Run` has a new `texture` and a new run starts when it changes; `Renderer2D` draws the run from that texture. `Renderer::CreateTexture` takes a `TextureFilter` (`Nearest`, the default, or `Linear`). `TextureId` moved to the new `graphics/textureid.hpp` (still reached through `graphics/renderer.hpp`).

## [0.25.0] - 2026-12-28

### Added
- **Linux package script** (`scripts/package-linux.sh`, [docs/steam-deck.md](docs/steam-deck.md)): builds Tangle Run for Linux and the Steam Deck with an encrypted `assets.pak` into a folder and `.tar.gz`. CI runs it and starts the packed game headless.
- **Prefab overrides in the Inspector** (editor): an entity in a prefab copy shows which fields, components and removed components differ from the prefab version the copy remembers (overridden fields in blue with *revert*, *remove*, *restore* and *revert all*). `editor::FindOverrides`, `RevertOverride` and `PrefabOverrides` are new, and `PanelState` gets `prefabOverrides` and `revertOverride` hooks (null by default).
- **Prefab copies in other scenes follow the prefab too** (editor): a copy remembers which version of its prefab it was last updated to (`PrefabInstance::base`, new field, empty in old scenes), and the editor keeps saved versions in `prefabs/.history`. Opening a scene updates its stale copies (the scene then shows as changed), and *Edit > Prefab > Update copies in other scenes...* previews and saves the other scene files. Copies saved before this have no version, so they are skipped (with a log line each time the scene opens) until *Revert to prefab* gives them one. `editor::UpdateStaleCopies` and `UpdateCopiesInSceneFiles` are new. Build settings leaves `.history` out of builds.
- **Prefab copies follow the prefab** (editor): *Apply to prefab* now updates every other copy of that prefab in the open scene, and each copy keeps its own tweaks. Entities of a prefab and its copies are matched by a new `ecs::PrefabPart{id}` component (`ecs/prefabpart.hpp`, Provisional, registered with the engine components; scenes without it load unchanged). A field a copy changed keeps its value, an unchanged one takes the prefab's new value; entities added to the prefab appear in copies, dropped ones go unless the copy edited them, and entities a copy deleted stay deleted. The copy's root keeps its placement and name, and entities keep their ids, so references to them survive. `editor::SyncCopyToPrefab` and `AssignPrefabParts` are new; `ApplyToPrefab` takes an optional `ApplyReport*`. A copy made before this has no part numbers and is skipped (Revert to prefab refreshes it). No runtime or scene format change.
- Web build (Provisional): Tangle Run builds with Emscripten to a WebAssembly page and an itch.io zip
  (`scripts/package-web.sh`, [docs/web-build.md](docs/web-build.md)). On the web `Application::Run` gives the browser one
  frame at a time and doesn't return; desktop behaviour is unchanged.

### Fixed
- **A damaged save file could stop the program** (`core::ParseSaveData`, `LoadSaveData`): a carriage return in the middle of a line reached the checks in `SaveData::Set`, which abort (in a key in every build, in a value in Debug). It is now a `ParseError` with its line and column, like a key with no value.
- **`save::WriteSave` could throw on Windows** when it logged a warning about a file whose path has characters outside the system's code page, as some user names do. Both warnings now give the path in UTF-8.
- `scripting/scriptmanager.hpp` compiled with a narrowing constant on targets where `std::size_t` is 32 bits.

## [0.24.0] - 2026-12-24

### Added
- **Lights in scripts and the editor** (Provisional, [docs/lighting.md](docs/lighting.md)): `Renderer2D::UseLighting(Lighting&)` reads the lighting settings from a world resource, `ecs::LightingSystem` advances `Lighting::time` for flicker, and Lua has `Lighting.SetEnabled/IsEnabled/SetAmbient/Ambient/SetLitBelowLayer`. The editor draws a ring at the radius of each selected `Light`. `kScriptApiVersion` stays 1 (additive).
- **2D lights and dark rooms** (`graphics/light.hpp`, Provisional, see [docs/lighting.md](docs/lighting.md)): a `Light` component (radius, colour, intensity, falloff, flicker) and `Renderer2D::Lighting()` (`enabled`, `ambient`, `litBelowLayer`, `lightMapDivisor`, `maxLights`, `time`). When enabled, the layers below `litBelowLayer` are darkened to `ambient` and lit by the lights; layers above stay bright. Works on every backend with no shaders; off by default, and nothing extra is drawn then. `Renderer::BackendName()` names the SDL backend in use. `DrawBatch::Run` gains `overlay`, and `DrawBatch::Lights()` returns the lights to draw.
- **Additive blending** (`graphics/blend.hpp`, Provisional): `Shape`, `Sprite` and `ParticleEmitter` have a `blend` field, `BlendMode::Alpha` (default) or `BlendMode::Additive`, which adds the colour to what is behind it, for glows, fire and light beams. Scene JSON takes `"blend": "Additive"`; scenes without it are unchanged. `DrawBatch` runs never mix blends, so layer order is kept. First step of 2D lighting.

### Fixed
- Opening an encrypted pack no longer trips a GCC 15 `-Warray-bounds` warning (an error with warnings as errors) in a Release build.
- With an odd logical size, the light map was a pixel short and lights sat half a pixel off; it is now rounded up and scaled by its own size. The per-frame light buffers are reused.
- **Sounds with `maxInstances` stopped playing after a few plays** (`engine::audio::AudioDevice`): a sound that SDL resamples (one with `pitchVariance`, or whose sample rate is not the device's) never counted as finished, because its last few frames stayed queued. Once `maxInstances` of them had played, the sound was refused from then on. The same fault kept `IsVoicePlaying` true after such a sound had ended, kept the music ducked after such a jingle, and made finished voices look busy when a new sound needed one. `Play` now flushes the stream of a sound that does not loop.

## [0.23.0] - 2026-12-22

### Changed
- **Tangle Run's enemy AI is in Lua** (`game/assets/scripts/ai.lua`): where each enemy aims (patrol corners, Grit, Snare, Clasp, Wisp) and which way it turns (steering towards a target, shortest path home, random turns when frightened). `EnemySteeringSystem` still handles arrivals, speed, the door and turn-backs, and asks the script with `SteerEnemy` for the turn; grid stepping and the tile map stay in C++. The C++ `steering.hpp` and the targeting functions of `targeting.hpp` (`SteerTowards`, `SteerAlongPath`, `SteerRandomly`, `ChaseTarget`, `PatrolTarget`, ...) are gone; `FindHouse` stays. Their tests are now Lua-driven (`tests/game/ai_tests.cpp`).

### Added
- **More of the Lua API** (`engine::scripting`, Provisional, see [docs/scripting.md](docs/scripting.md)): `Input` gains pad buttons, sticks, triggers, mouse, last device and typed text; `OnCollisionEnter` / `OnCollisionExit` callbacks; `World.OverlapBox/OverlapCircle/OverlapPoint/Raycast/Layer`; and `Random` (`Unit`, `Range`, `Chance`, `Choice`, `Shuffle`, `Weighted`, `Seed`), backed by a seeded `core::Random` that C++ can reach with `ScriptManager::Rng()` / `SeedRandom()`. All additive, so `kScriptApiVersion` stays at 1.
- **Lua can spawn and change entities** (`engine::scripting`, Provisional, see [docs/scripting.md](docs/scripting.md)): `World.Spawn{name, x, y, components}`, `World.SpawnPrefab(asset, x, y, onSpawn)` and `entity:Add/Remove/Has(componentName)` for any component registered in the world's `TypeRegistry`. Requests are queued and applied when the script system's registry loop ends (also after `OnCollision`), so they are safe inside `OnFixedUpdate`.
- **Lua physics bindings**: `entity:VX/VY/SetVelocity/AddVelocity/SetBody/Contacts/OnGround/InWater/WaterDepth` over `collision/physics.hpp`, and `Physics.Gravity/SetGravity`.
- **Lua camera, screen, particle and animator bindings** (Provisional): `Camera.*` (position, zoom, shake, screen/world conversion), `Screen.*` (fades and flash), `Particles.Burst/BurstAt/Clear` and `entity:SetFloat/SetBool/SetTrigger/GetParam/AnimState`. `BurstAt` and `Clear` are queued like spawns, and queued component/effect ops no longer need a `TypeRegistry` unless they touch components. `kScriptApiVersion` stays 1 (additive).
- **Lua hierarchy and component fields** (Provisional): `entity:Parent()/Children()/SetParent()` (cycles refused) and `entity:Get(name)` (a table copy of a registered component) / `entity:Set(name, fields)` (queued, changes only the given fields, adds the component if missing). `kScriptApiVersion` stays 1 (additive).
- **Lua Save, Loc, Tween and Scene bindings** (Provisional): `Save.Flag/SetFlag/HasFlag/Value/SetValue/IsRemoved/MarkRemoved` over `save::WorldState`, `Loc.Get/Has/Format/Language/SetLanguage/Languages` over `data::Localization`, `Tween.Position/Rotation/Scale/Value/StopAll` (a Sequencer per tween, ticked by the script manager) and `Scene.Load(name)`, which calls the loader a game sets with `ScriptManager::SetSceneLoader`. `kScriptApiVersion` stays 1 (additive).
- **Lua audio bindings**: `Audio.Play` (returns a `Voice` with `Stop`, `Fade`, `IsPlaying`), `PlayMusic`, `StopMusic`, bus and master volumes. They go through the new `scripting::ScriptAudio` interface, set with `ScriptManager::SetAudio`; `scripting/devicescriptaudio.hpp` has a header-only `DeviceScriptAudio` for an `audio::AudioDevice`. The scripting library still does not link the platform. All of it only adds to the Lua API, so `kScriptApiVersion` stays at 1.

## [0.22.1] - 2026-12-18

### Fixed
- **v0.22.0 did not build on MSVC 19.51 (Visual Studio 2026)**: missing double braces on `std::array` initialisers (C5246, an error under `/Wall /WX`) in `game/src/controls.cpp`, `tests/ecs/scene_tests.cpp` and `tests/editor/editorgame_tests.cpp`. The engine library itself was not affected.
- **Build race on the game's asset copies**: the editor and devui asset-copy targets now depend on `game_assets`, so the three copies into one output folder run one after another (a parallel build could fail with "Permission denied").
- Two comments in `application.hpp` named `core::FormatSummary` and `core::FrameCsvHeader`, which moved to `core::detail` in 0.22.0.

## [0.22.0] - 2026-12-18

### Breaking changes for game projects
- **The deprecated forwarders are removed** (they were deprecated in v0.20.0 and kept through v0.21.0): the header `core/typename.hpp` (include `core/internal/typename.hpp`, which is Internal), and the old names that moved into `detail` namespaces: `audio::ClampVolume`, `PitchRatio`, `CrossfadeGains`, `Crossfade`, `FadeGain`; `core::ApplyTimeRequest`, `FillTimeInfo`, `FormatSummary`, `FrameCsvHeader`, `FrameCsvRow`, `kPackHeaderBytes`, `kPackMaxEntries`, `kPackMaxPathBytes`, `kPackFlagEncrypted`, `kPackSealOverhead`, `Crc32`, `IsValidPackPath`, `PackPathOf`; `engine::ReportAssertFailure`; `graphics::Ancestry`, `ResolveAncestry`, `Intersect`, `SilhouetteOf`, `OutlineOf`, `kAtlasWidth`, `NormalizeResolutions`, `FrameDelaySeconds`. Each now lives only in `engine::<module>::detail` and is Internal (no promise); a game that still uses one should stop, since nothing public replaces them.
- Provisional changes that can need an edit (details under Changed): a one-shot particle emitter destroyed right after its burst now takes the burst with it, `StockFontSheet()` returns more than 94 sprites, and `CameraZones::Update` / `Snap` return a value.

### Removed
- The `[[deprecated]]` forwarders and `core/typename.hpp` listed above, as announced in v0.20.0 (postponed once in v0.21.0). The consumer CI job no longer builds the forwarder checks.

### Added
- **World state across room unloads** (`save/worldstate.hpp`, Provisional): `save::WorldState` remembers global flags, entities removed from a map (by `MapOwner` and `StableId`) and per-entity integer values, re-applies the removals when a map loads again (`ApplyRemovals`), and reads and writes JSON for a save's `data`. `save::EntitiesWith<Ts...>` lists the entities with given components, to pass to `SaveEntities` so a save need not hold the whole loaded world. See [docs/saves.md](docs/saves.md).
- **Water zones** (`collision/physics.hpp`, Provisional): a `WaterZone` component (width, height, `gravityScale`, `drag`, `maxSpeed`; registered for scenes) changes gravity, drag and speed for `PhysicsSystem` bodies whose centre is inside it, and an optional `Submerged` component on the body reports `inWater` and `depth`. `FindWaterZone(registry, box)` asks the same question for a body you step yourself. See [docs/physics.md](docs/physics.md).
- **`Tileset::sprite`** (Provisional): a Tileset can name a sprite in a `SpriteLibrary` (saved in scenes), and `tilemap::ResolveTilesetSprites(registry, library, &missing)` sets each named tileset's `source` from it, so a game that packs its atlas at run time no longer rewrites every tileset after each room load. Tilesets with no name are untouched. See [docs/tilemap.md](docs/tilemap.md).
- **Moving platforms and pushable crates** (`collision/platforms.hpp`, Provisional): `MovePlatform(registry, physics, solidIndex, dx, dy)` moves a `PhysicsWorld` solid and carries, pushes and (returning them) crushes ECS bodies; `PushMove(registry, physics, pusher, dx, maxChain)` walks a body and shoves `Pushable` crates ahead of it, a chain at a time. `PlatformRider` and `Pushable` tags are registered for scenes. A `PushMove` overload on plain `Body` values and `AppendBodySolids` serve code that keeps its own bodies. See [docs/physics.md](docs/physics.md).
- **Doors for free movement** (`maps/portals.hpp`, Provisional): a `Portal` rectangle (`toMap`, `toSpawn`), a `FreeSpawn` named arrival point, and a `PortalTrigger` tag for the player, all registered for scenes. `PortalSystem` asks the existing `MapTransition` to go when a trigger body touches a portal; `FindFreeSpawn`, `FirstFreeSpawn`, `PlaceAtFreeSpawn` and `PlaceAt` put the body down (position, zero `Velocity`, no slide). `TouchedPortal` is the query alone. See [docs/maps.md](docs/maps.md).
- **Camera rooms as scene data** (`graphics/roomzone.hpp`, Provisional): a `RoomZone` component (width, height, transition; the entity's Transform is the top-left) registered for scenes, and `BuildCameraZones(registry, zones, &entities)` that fills a `CameraZones` from every `RoomZone`, so each room's camera limits live in its scene file and unload with it. See [docs/camera-effects.md](docs/camera-effects.md).
- **Looping sounds and voice handles** (Provisional, `audio/`): `PlayOptions::loop` repeats a sound with no gap, `AudioDevice::Play` now returns a `VoiceHandle` (ignoring it still compiles), and `StopVoice(handle, fadeSeconds)`, `FadeVoice(handle, level, seconds)` and `IsVoicePlaying(handle)` control it. A stale handle is harmless. The loop is kept topped up by `AudioDevice::Update()`, so call that once a frame. Room ambience no longer needs restarting on a timer. See [docs/audio.md](docs/audio.md).
- **WAV music** (Provisional): `PlayMusic` plays `.wav` files as well as `.ogg`. A WAV is decoded when it starts, so long tracks are better as Ogg.
- **Stable ids for scene entities** (`ecs/stableid.hpp`, Provisional): a `StableId` component (registered for scenes), `FindByStableId`, `MaxStableId`, `AssignStableId`, `EnsureStableIds` and `RenumberStableIds`. The editor assigns an id to each entity it creates, renumbers duplicates and pastes, and gives an old scene its ids on its first save, so a game can key save data on an id instead of a tile position. Scenes without ids load unchanged. See [docs/scenes.md](docs/scenes.md).
- **`input::KeyLabel` and `input::FindKeyByLabel`** (`input/names.hpp`): player-facing text for a key ("SPACE", "PAGE UP", "ESC", "1"), upper case like `PadButtonLabel`, for a rebinding screen. `KeyName` stays the saved name.
- **Particle ownership** (Provisional): a particle is destroyed once its emitter is gone, so unloading a room (`DespawnMap`) clears its sparks (`ParticleEmitter::ownParticles`, default true; `Particle::owner`). New `ecs::BurstAt(world, look, position, count, owner)` fires a one-off burst with no throwaway emitter entity, optionally owned by a room entity, and `ecs::ClearParticles(registry)` removes every particle. Behaviour change: a one-shot emitter that is destroyed right after its burst now takes the burst with it; set `ownParticles = false` or use `BurstAt`. Tangle Run's sparks use `BurstAt`.
- **Animator any-state transitions and graph files** (Provisional): `AnimatorGraph::anyState` holds transitions taken from every state (tried before a state's own; `toSelf` allows one into the current state). Graphs load from JSON with `ParseAnimatorGraph` / `LoadAnimatorGraph` (`graphics/animatorgraphfile.hpp`; clips by sprite name or spelled out; every problem reported with its place), are kept by name in an `AnimatorGraphs` resource, and `Animator` is now registered for scenes with one `graph` field (the graph name). `AnimatorSystem` adds the `Animation` an Animator needs. See [docs/animator.md](docs/animator.md).

### Fixed
- **"First one" lookups no longer depend on entity numbers** (Provisional): `FindFreeSpawn`, `FirstFreeSpawn`, `TouchedPortal`, `FindWaterZone`, water in `StepPhysics` and `BuildCameraZones` took the first match by entity number, and freed numbers are reused, so the same room could give a different spawn, door or zone on a second visit. They now use a fixed scene order: lowest `StableId`, then top-left position, then entity number. Added `ecs::SceneOrderLess`, `ecs::InSceneOrder` and `Registry::EntitiesOf<T>()`. `FindWaterZone` also scans only `WaterZone` entities, not every entity.

- **MSVC `C1128` in `enginecomponents.cpp`**: the engine now builds with `/bigobj`, because the component registration file has more sections than a default object file allows.

### Changed
- **Coding standard**: clang-tidy in CI now also checks the C++ Core Guidelines (`cppcoreguidelines-*`, `misc-const-correctness`, `modernize-use-nodiscard`), with the carve-outs in [docs/coding-standard.md](docs/coding-standard.md). No behaviour change; a few helpers gained `[[nodiscard]]` and the stb_vorbis buffer is freed by a `unique_ptr`.
- **`CameraZones::Update` and `Snap` report a room change** (Provisional): they now return `std::optional<RoomChange>` (`from`, `to`), set once on the update that moves the target into another room (`from` is empty for the first room found), so a game can load the next room, switch music or update a map without comparing `Current()` itself. Ignoring the result still compiles.
- **Animator** (Provisional, so no deprecation period): entering a state starts its clip over, so a transition from a state to itself restarts the clip; the update that puts a new animator in its entry state no longer takes a transition from it (the entry state is shown for one update at least). `graphics/animator.hpp` was missing from the consumer-check list of Provisional headers and is added.

- `PlayMusic` with an unsupported file type (`.mp3`, `.flac`, no extension) now fails with an error that names the extension and says `use .ogg or .wav`, instead of "not a readable Ogg Vorbis file".
- **The stock font covers most of Latin-1** (`graphics/stockfont.hpp`): accented letters (`À` to `ÿ`, `Ÿ`), `ñ ç ß`, `Æ æ Ð ð Ø ø Þ þ Œ œ`, `¡ ¿ « »`, `° ± × ÷ ¢ £ ¥ § µ ¶ · ª º ¨ ´ ¸ ¹ ² ³`, curly quotes, `–` `—`, `•`, `…` and `€`, so Spanish and French text shows without a hand-drawn font. `StockFontSheet()` now returns more than 94 sprites (ASCII first, then the rest, named by their UTF-8 characters), so code that counted them must not assume 94. Not covered: no-break space, soft hyphen, `© ® ¤ ¦ ¬ ¯ ¼ ½ ¾`, Greek and Cyrillic. A game's own sprite of the same name still replaces a stock glyph in a `SpriteLibrary`.

## [0.21.0] - 2026-12-17

### Breaking changes for game projects
- **`grid::GridActor` is split: the moving part is a new `grid::GridMotion` component** (Provisional API, so no deprecation period). `GridActor` keeps what a scene saves: `column`, `row`, `facing`, `speed`, `runSpeed`, `solid`, `blockedBy`. `wanted`, `running`, `bumped`, `arrived`, `stepping` and `progress` moved to `GridMotion`, which `Request(registry, entity, direction, run)` or `UpdateGridActors` adds when it is missing; the game writes only `wanted` and `running` (through `Request`), and the rest is the system's. Scene files are unchanged. To update: `Request(actor, d)` becomes `Request(registry, entity, d)` (or `Request(motion, d)` on a `GridMotion&`); `actor.arrived`, `actor.bumped`, `actor.stepping` become the same names on `GridMotion` (`MotionOf(registry, entity)` gives a standing one if there is none); `CellInFront`, `ActorPosition`, `ActorCentre` and `ClipFor` take the `GridMotion` as an extra argument.

### Deprecated
- Removal of the `detail` move forwarders and `core/typename.hpp` is postponed from v0.21.0 to v0.22.0 (v0.20.0 said "next minor"). They still work and warn. (Removed in 0.22.0.)

### Added
- **Map loading helpers** (from the Critter v0.20.0 release-candidate run, Provisional): `maps::LoadMapScene` loads a scene file and tags its entities with `MapOwner`; `content::SceneMapLoader` is a ready `MapLoader` for scene-file maps that keeps the load's warnings (hand-written loaders tended to copy only the errors); `maps::FirstSpawn` and `maps::PlaceActorAt` place the player on a map's first spawn point. See [docs/maps.md](docs/maps.md).
- **Tangle Run feel** (game only): a screen shake when the player is caught or eats an enemy (`CameraShake`), and spark bursts for pellets, power pellets, enemies eaten and the catch (`ParticleEmitter` with `Lifetime`). Sparks stop while paused. Fast pellet eating now limits overlapping `Eat` sounds (`maxInstances`, `cooldownSeconds`). Camera zones, physics, the animator and localization were left out on purpose: the maze is one screen with grid movement, and the text is short and English-only.
- **Localization** (`data/localization.hpp`, Provisional): `data::Localization` loads one JSON string table per language (`en.json`, `fr.json`, ...), switches language at run time with `SetLanguage`, falls back to a fallback language and then to the key, fills `{0}` placeholders with `Format`, and reports missing translations as warnings. UTF-8 text, loads through the `AssetSource`. See [docs/localization.md](docs/localization.md).
- **Camera effects**: `CameraShake` (`graphics/camerashake.hpp`, trauma-style, seeded, writes `Camera::offset`), `CameraFollowOptions::deadZone` (default 0, so following is unchanged), and `ScreenFade::Flash(colour, seconds)`. See [docs/camera-effects.md](docs/camera-effects.md).
- **Physics bodies** (`collision/physics.hpp`, Provisional): `Velocity`, `RigidBody` (gravity scale, drag, bounce, speed limit), optional `BodyContacts`, a `PhysicsWorld` resource and `PhysicsSystem`. Bodies move a pixel at a time against the tile grid and solids, so nothing tunnels. Registered for scenes and the editor. See [docs/physics.md](docs/physics.md). Bodies pushing each other is not done yet.
- **Camera zones** (`graphics/camerazones.hpp`, Provisional): `CameraZones` splits the world into rooms and gives `FollowCamera` the limits of the room the target is in, gliding (or cutting) between rooms. See [docs/camera-effects.md](docs/camera-effects.md).
- **Particles** (`ecs/particles.hpp`, Provisional): a `ParticleEmitter` component (rate, burst, life, speed, cone, size, colour fade, gravity) and `ParticleSystem` for the scheduler. Particles are ordinary entities with a circle `Shape`, so they draw with everything else; `ParticleSettings` holds the cap and the seeded random numbers. `ecs::Burst(registry, emitter, n)` fires a one-off. `ParticleEmitter` is registered for scenes and the editor. See [docs/particles.md](docs/particles.md).
- **Animator state graph** (`graphics/animator.hpp`, Provisional): an `Animator` component runs a shared `AnimatorGraph` of states (each a `Clip`) and transitions with parameter conditions (`Greater`, `Less`, `Equal`, `IsTrue`, `Trigger`, ...), optional exit times, and `AnimatorStateChanged` events. `AnimatorSystem` picks the clip; `AnimationSystem` draws it. Runtime only (built in code, not saved in scenes). See [docs/animator.md](docs/animator.md).
- **Audio mixer groups** (`audio/`, Provisional additions): a `Bus::Voice` bus for spoken lines, `AudioDevice::FadeBusVolume` / `IsBusFading` to fade any bus's volume over time (moved along in `Update()`), and per-sound limits in `PlayOptions` (`maxInstances`, `cooldownSeconds`, `limitKey`) with a `PlayCounters::limited` count of the plays they refuse. `Bus::Voice` is added after the existing buses, so their values do not change. See [docs/audio.md](docs/audio.md).

### Fixed
- **The engine's own build on MSVC 14.52**: braces on the `std::array` initialisers in `graphics/stockfont.cpp` (`BlankRows` and `SmallAccent`) that C5246 turned into errors under `/Wall /WX`. Same fix as `core/assetpack.cpp`.
- **Data tables: the first Save no longer reformats every row.** `WriteTableFile` keeps the line of each row that did not change, as it was written (hand alignment, spacing); only changed rows take the written form. `FormatTableFile` has an overload that takes the previous text.
- **Tile-map editor**: the Properties overlays and the warp, spawn and character markers now show with the Select tool too, not only with a paint tool. Marker labels have a dark backing and are pulled left at the map's right edge instead of being cut off. Needs a look in a live window.
- **Asset packs and loose files outside the pack's root**: `UseAssetPack(..., key, looseOutsideRoot)` (default `false`, so nothing changes) lets a game pack only its `assets/` folder and still read its own `data/` folder beside it as plain files. Anything under the root still comes from the pack alone, so a file missing from the pack is not found loose. `PackSource::SetLooseOutsideRoot` is the same switch.
- **scripts\\pack-assets.bat** finds `engine_pack.exe` through the `ENGINE_PACK` environment variable, this checkout's `build\msvc`, or a search of the `build` folder under the folder you run it from; relative paths now mean the folder you run it from. Not run on Windows yet.
- **Build settings file**: paths are written with forward slashes, `keyId` is written as a whole number (`1`, not `1.0`), and the manifest's `engineVersion` is the engine's version when the game does not pass one.
- **The engine's own build on MSVC 14.51**: braces on the `kMagic` initialiser in `core/assetpack.cpp` (C5246 under `/Wall /WX`), so the engine builds on its own, not only inside a game.
- **docs/api-stability.md** no longer says nothing is marked `[[deprecated]]`.

## [0.20.0] - 2026-12-16

### Breaking changes for game projects
- **Adding or removing entities or components inside `Each` or a hook now aborts in Release builds** (it only asserted in Debug before). Fix the loop to defer the change until after iteration.
- **`ENGINE_BUILD_SCRIPTING` is now off by default**, including when the engine is the top-level project (v0.19.0 turned it on there, because the sample game needs it). Configuring the sample game (`ENGINE_BUILD_GAME=ON`, the default for the top-level project) still turns it on by itself, so building Tangle Run is unchanged. What changes: a top-level configure with `-DENGINE_BUILD_GAME=OFF` no longer builds Lua or its tests, so pass `-DENGINE_BUILD_SCRIPTING=ON` if you want them. A game that fetches the engine is unaffected: it was already off as a dependency.

### Deprecated
- **Internal helpers moved into `detail` namespaces** (see section 3.2 of [docs/api-stability.md](docs/api-stability.md)). The old names still work and warn; they are removed in the next minor release. They were plumbing for the engine and its tests, so most games are not affected. Moved: `audio::ClampVolume`, `PitchRatio`, `Crossfade`, `CrossfadeGains`, `FadeGain`; `core::Crc32`, `IsValidPackPath`, `PackPathOf`, `kPackHeaderBytes`, `kPackMaxEntries`, `kPackMaxPathBytes`, `kPackFlagEncrypted`, `kPackSealOverhead`, `ApplyTimeRequest`, `FillTimeInfo`, `FormatSummary`, `FrameCsvHeader`, `FrameCsvRow`; `graphics::Ancestry`, `ResolveAncestry`, `Intersect`, `NormalizeResolutions`, `FrameDelaySeconds`, `SilhouetteOf`, `OutlineOf`, `kAtlasWidth`; and `engine::ReportAssertFailure` (what `ENGINE_ASSERT` and `ENGINE_VERIFY` call; the macros use the new name). Call them through `detail::` if you really need them: with engine-typed arguments (for example a `FixedTimestep` or `Image`), an unqualified call can find both the old forwarder and the new function and be ambiguous.
- `core/typename.hpp` is now `core/internal/typename.hpp` (an Internal header, so no promise). The old path still works and forwards; it is removed in the next minor release.

### Changed
- **`ComponentPool::Add` is exception safe**: the component is constructed first, so a throwing constructor leaves the pool unchanged. `Remove` is documented and tested to do the same. Nothrow moves are not required.
- **Structural changes during `Each` or a hook now abort in Release too** (`AssertNotIterating` is `ENGINE_VERIFY`, not `ENGINE_ASSERT`). Before, only Debug builds caught adding or removing entities and components while iterating. A game that did this in Release will now stop with a message instead of misbehaving.
- Entity ids and pool slots that would reach the reserved `UINT32_MAX` are caught with `ENGINE_VERIFY`.
- A source built into `engine::core` that includes SDL now fails at configure time, naming the file. A new `consumer` CI job builds a downstream-style project (`tests/consumer`) against `engine::core` / `engine::platform` and checks the core tool links without SDL.
- Every Provisional header says so in a comment, and the consumer CI project now compiles every public header on its own (`tests/consumer`; see [docs/api-stability.md](docs/api-stability.md)).

### Added
- [docs/api-stability.md](docs/api-stability.md): a draft of what games can rely on (public targets, headers, options) and the versioning and deprecation policy. Nothing is enforced yet.

## [0.19.0] - 2026-12-14

### Breaking changes for game projects
- **Scripting is required for the sample game.** Build with `-DENGINE_BUILD_SCRIPTING=ON` (now the default when the engine is the top-level project; as a dependency it stays off). `ENGINE_BUILD_GAME` without it is an error. Tangle Run's rules live in `game/assets/scripts/rules.lua`, and the old C++ rule handlers (`AddPelletScore`, `AddPowerPelletScore`, `CheckLevelCleared`, `AddEnemyScore`, the event forms of `LoseLife`, `CompleteLevel` and `FrightenEnemies`) are gone.
- **Encrypted packs need a key file, and there is no built-in key.** Package in the editor is refused without a generated key unless *Encrypt assets.pak* is unticked; `engine_pack` needs `--key`/`--key-id` or `--no-encrypt`. A game that opens an encrypted pack must be built with `-DENGINE_PACK_KEY_FILE` (and `-DENGINE_PACK_KEY_ID`). A game with a key refuses plain packs.
- Asset reads now go through `AssetSource`; the default source reads plain files as before, so games that don't pack assets are unaffected.

### Added
- **Lua scripting** (`engine::scripting`, optional, Lua 5.4.8 + sol2 3.5.0, see [docs/scripting.md](docs/scripting.md)), in six phases: the VM and `ScriptComponent` with `OnCreate`/`OnStart`/`OnFixedUpdate`/`OnEnable`/`OnDisable`/`OnDestroy` (no variable-rate `OnUpdate`) and `OnCollision(other)`; entity, component and game bindings; `Events`, `Timer`, `World.Find` and global scripts; hot reload with `SaveState`/`LoadState` and callback profiling; an instruction budget, memory limit and `kScriptApiVersion`. Scripts are trusted code (no mod sandbox) and ship in the `.pak` like any asset. Spawning, physics and audio bindings were added after (see Unreleased).
- **Encrypt assets.pak** in Build settings (on by default): the editor's Package seals `assets.pak` with a key file you generate (a **Generate key** button makes one next to the editor's settings; no key means Package is refused with a reason), so the pack isn't readable in a text editor. There is no built-in key. `engine_pack` now makes you choose a key (`--key`/`--key-id`) or `--no-encrypt`; `engine_add_pack` stays plain without `KEY_FILE`. New `core::WritePackKeyFile`. Build the game with the same key (`-DENGINE_PACK_KEY_FILE`) to open an encrypted pack.
- `scripts/pack-assets.bat`: runs `engine_pack.exe` from `build\msvc` with valid arguments (defaults to `game\assets` into `build\assets.pak`, plain; add a key file and id to encrypt; `--make-key <file>`).
- **Encrypted asset packs**: `engine_pack --key <file> --key-id <n>` (and `--make-key <file>`), `engine_add_pack(... KEY_FILE KEY_ID)`, `core::PackKey`, `ParsePackKey`, `ReadPackKeyFile`, `PackWriter::SetKey`, and a key argument on `AssetPack::OpenFile` / `OpenMemory` / `UseAssetPack`. The index (file names) and every file are sealed with XChaCha20-Poly1305 (vendored Monocypher 4.0.2, `thirdparty/monocypher`), so a pack hides its contents and any change to it is refused; a game with a key refuses plain packs. The sample game takes `-DENGINE_PACK_KEY_FILE=` / `-DENGINE_PACK_KEY_ID=`; Build settings gets *Key file* and *Key id*. Pack format version 1 is unchanged (flags bit 0, key id). `*.packkey` is git-ignored. See [docs/asset-packs.md](docs/asset-packs.md).
- **Tangle Run's rules are in Lua** (`game/assets/scripts/rules.lua`): what eating a pellet, a power pellet or an enemy does, being caught and clearing the level. C++ still detects the events and runs movement, enemy AI, rendering and sound. `ScriptManager::Emit(name, args...)` publishes an event to scripts from C++. `ENGINE_BUILD_SCRIPTING` is now on by default when the engine is the top-level project (the game needs it; `ENGINE_BUILD_GAME` without it is an error); as a dependency it stays off. The old C++ handlers `AddPelletScore`, `AddPowerPelletScore`, `CheckLevelCleared`, `AddEnemyScore`, the event forms of `LoseLife`, `CompleteLevel` and `FrightenEnemies`, are replaced by plain functions the script calls (`PelletsLeft`, `ClearLevel`, `NextEnemyPoints`, ...).
- **Packing assets**: the `engine_pack` tool (`engine_pack <folder> <output.pak>`, needs no SDL, `ENGINE_BUILD_PACKER`, on by default), the CMake function `engine_add_pack(<target> FOLDER <dir> OUTPUT <file>)` for a game's own build, `core::AddFolderToPack` and `core::UseAssetPack` (opens `assets.pak` and makes it the asset source). The sample game uses `assets.pak` next to its executable when there is one, and `-DENGINE_PACK_GAME_ASSETS=ON` packs its assets instead of copying them. The editor's Build settings **Package** now writes `assets.pak` (a new *Pack assets into assets.pak* checkbox, on by default; off gives the old `assets/` folder) and removes the other form from the output. See [docs/asset-packs.md](docs/asset-packs.md).
- **Asset packs, format version 1** (`core/assetpack.hpp`): `PackWriter` collects files by relative path and writes one pack file (little-endian, sorted, same bytes for the same files, a CRC-32 per file and for the index); `AssetPack::OpenFile` / `OpenMemory` check a pack before trusting any of it and refuse a cut-short, damaged or unsupported one with a message; `PackSource` is an `AssetSource` that serves a pack's files under a root folder, so `SetAssetSource(&packSource)` makes every loader read from the pack. Nothing makes packs yet (a packer tool and the editor's Package button come next) and games are unchanged. Reserved for later: compression.
- **Asset source** (`core/assetsource.hpp`, `AssetSource`, `LooseFolderSource`, `core::Assets()`, `ScopedAssetSource`): the one place the engine reads game assets from. Images, sounds, music, scenes, data tables, sprite sheets and the sample game's maps and difficulty table now ask the current source for bytes, a folder listing or a change stamp instead of opening files themselves. The default source reads plain files exactly as before, so nothing changes for a game; it is the seam for a packed asset file later (see `plans/asset-packaging-plan.md`). New entry points: `core::ReadAssetBytes`, `core::ReadAssetText`, `core::LoadAssetJson`, `graphics::LoadImageFromMemory`, `audio::LoadSoundFromMemory`. Save files, settings and screenshots still use plain files (`core::LoadJson`, `ReadTextFile`).
- Editor: Assets panel **Find references** and **Rename...** for the selected sprite, sound or prefab (`editor/assetrefs.hpp`, `AssetBrowserHooks`): lists every scene and prefab field that names it, and renames the asset (a manifest line, a sound file or a prefab file) together with those names. Fonts can be searched but not renamed; names in C++ are not touched.
- Editor: *Save as prefab...* in the Hierarchy right-click menu of an entity.
- `graphics::Hidden` (a tag: the entity and its children are not drawn) and `ecs::Locked` (a tag: the editor will not pick or move it); both registered as scene components. The Hierarchy has **H** (hide) and **L** (lock) buttons on every row, and a click on a selected row applies to the whole selection. Hidden and locked entities cannot be picked in the Viewport.
- Editor: Viewport shows the logical screen size, and a *Tile size* button sets the snap grid to the scene's tile size.

## [0.18.0] - 2026-12-12

### Added
- **Game-loop benchmarks** (`benchmarks/game_benchmarks.cpp`, tags `[collision]`, `[mover]`, `[draw]`, `[spawn]`): one player and many-vs-many collision queries (brute force against the grid), `MoveX`/`MoveY` for 100 and 1000 bodies on a 1000 x 100 tile map, `DrawBatch::Build` for 1k to 20k sprites and small circles, and spawn/destroy through the command buffer. Run in an optimized build (see the ninja-bench preset).
- **Whole-run frame timings** (`core/frametimings.hpp`): `FrameTimings` keeps the average and worst update time, draw time and frame time of a run; `TimeInfo` gains `lastUpdateSeconds`, `lastRenderSeconds` and `lastFrameSeconds` for the last finished frame; `Application::Timings()`. `--bench-frames N` (`SetBenchFrames`) runs N frames, logs one summary line and exits, and `--frame-csv PATH` (`SetFrameCsv`) writes a CSV row per frame for a soak run. The sample game and editor accept both flags.
- **Cheaper small circles**: a circle now gets 8 to 24 rim points by its on-screen radius (`DrawBatch::CircleSegmentsFor`) instead of always 24, so thousands of small circles (bullets) cost closer to sprites. Big circles are unchanged.
- **Raw sticks** (`Gamepad::RawLeft()` / `RawRight()`, `Input::PadRawRightStick()`): the stick positions before the deadzone, for games that want their own dead zone or response curve.
- **Mixer counters** (`AudioDevice::Counters()`, `PlayCounters`): how many sounds were played, how many of those cut off a playing sound (stolen) and how many were dropped because every voice was busy with something more important, since the last `ResetCounters()`.
- **`Lifetime` and `KillOutside`** (`ecs/lifetime.hpp`): an entity that destroys itself after N fixed updates, or once its Transform is outside a `KillArea` (usually `KillArea::Of(camera)`) by more than a margin. `LifetimeSystem` and `KillOutsideSystem` for the scheduler; deaths go through the command buffer, so a thing that qualifies twice is destroyed once. Registered for scenes and prefabs.
- **Kinematic mover** (`collision/mover.hpp`): `MoveX` / `MoveY` move a `Body` through a `TileGrid` and `Solid`s a whole pixel at a time (no tunnelling), with `stepUp` for slopes, `snapDown` for downhill, one-way platforms and `dropThrough`; `MoveSolid` carries riders, pushes bodies and reports crushes. Last part of the collision work.
- **Tile collision shapes** (`collision/tileshapes.hpp`): blocks, top-only platforms and slopes (heights at each end of a tile), `TileGrid` with `Overlaps` and `TopOnlyUnder` in whole pixels, `Tileset::shapes` (saved in scenes) and `BuildTileGrid` from a map. A tile with only the `kSolid` flag is still a full block. Fourth part of the collision work; the mover follows.
- **`Collider` component and `ColliderSet`** (`collision/colliders.hpp`): a box or circle on an entity with a Transform (registered for scenes, prefabs and the editor), and a per-update snapshot with entity-based overlap queries, a grid fill and an optional sort by entity id for deterministic pair order. Third part of the collision work; tile shapes and the mover follow.
- **Collision grid broad phase** (`collision/grid.hpp`): `UniformGrid` for many-against-many overlap queries, rebuilt each update, with the same pairs in the same order as the direct queries so the two can be swapped. Second part of the collision work; the `Collider` component and tile shapes follow.
- **Collision shapes and pair queries** (`collision/shapes.hpp`, `collision/pairs.hpp`, `docs/collision.md`): `Box`, `Circle` and `Shape` with overlap tests between every pair, 32-bit layer masks, `Sweep` (a swept box test that reports time and side, so fast bodies cannot tunnel), and `ForEachOverlap` / `ForEachOverlapWith`, direct pair queries with a fixed report order. First part of the collision work.
- **Time scale and pause from a game** (`core/timecontrol.hpp`, `docs/time-control.md`): `Game::Time()` returns a `TimeLink` to a `TimeRequest` (set `timeScale` and/or `paused`) and a `TimeInfo` (settings in force, updates this frame, totals, stall-cap hits). `ScheduledGame` finds them as world resources. `FixedTimestep::StallCapHits()` counts the frames where the update cap dropped time.

## [0.17.0] - 2026-12-11

### Added
- **Flat-colour and outline sprites in `DrawList`**: `AddSprite` takes a `SpriteLook`. `Flat` draws every visible pixel of the picture in the tint colour (keeping its alpha): a silhouette or a white hit flash. `Outline` draws only a one-pixel outline just outside the shape (in picture pixels, so it scales with the sprite), for a see-through outline. Both come from copies of the atlas (`graphics::SilhouetteOf`, `OutlineOf`) that `Renderer2D` makes the first time they are used, so a game that never uses them pays nothing. The outline needs the transparent pixel `PackAtlas` leaves round each picture.
- **Filled triangles, quads and polygons in `DrawList`**: `AddTriangle`, `AddQuad` and `AddPolygon` fill shapes with free corners (in logical screen pixels), with a colour, layer and depth like the other adds. Quads and polygons must be convex. They are drawn as untextured triangle fans, so a shape that took a row of rectangles is now one item.
- **A depth key for `DrawList` items**: `AddRect`, `AddSprite` and `Text::depth` (for `AddText`) take a float `depth`, a sort key within the layer. Items with a depth draw after those without one, smallest first, and equal depths keep the order added; `graphics::kNoDepth` (the default) means unsorted, so nothing existing changes.
- **`--screenshot-after-updates N`** (`graphics::ScreenshotArgs::afterUpdates`, `Application::SetScreenshotAfterUpdates`): saves the first frame drawn once N game updates have run, then exits, so a scripted screenshot lands at the same point of the game on any machine. `--screenshot-after` still counts frames drawn.
- **Alpha in `graphics::Color`**: a fourth channel `a` (255 by default, so existing colours are unchanged). Rectangles, shapes, text, shadows and sprite tints draw see-through when it is below 255, and a tint's alpha multiplies the sprite's. In scene files a colour is `[r, g, b]` or `[r, g, b, a]`; an opaque colour still saves as three numbers.
- `graphics::Text` has `shadowColor`, `shadowX`, `shadowY` and `outlineColor`, `outlineWidth`: a drop shadow and an outline in one entity or `DrawList::AddText` call, instead of drawing the line twice. Off by default; all five are scene fields.

### Fixed
- **MSVC 14.51**: braces on the `std::array` initialisers in `grid/wander.cpp` and the editor's `prefabs.cpp` that C5246 turned into errors under `/Wall /WX`.

## [0.16.0] - 2026-12-09

### Added
- **devui: Dear ImGui debug tools without the editor** (`ENGINE_BUILD_DEVUI`, `engine::devui`, [docs/devui.md](docs/devui.md)). `devui::Overlay` is an `EditorHost` with the ImGui context, F1 toggle, panels and menu bar; **overlay windows** (`AddOverlayWindow`) are drawn every frame even while the overlay is hidden. `devui::TimedGame` and `AddPerfWidget` give an always-on performance widget (FPS, update and render time, entity count, frame-time graph, slowest systems). A game that wants only that no longer compiles the editor. `tangle_run_devui` is a sample, and `devui_tests` and a devui-only CI job check that devui does not depend on the editor.

### Changed
- **The `imgui` target moved** from `editor/` to `devui/`, and `imgui_demo.cpp` is a target of its own (`imgui_demo`), linked by `engine::editor` only. `ENGINE_BUILD_EDITOR` still works as before and turns `ENGINE_BUILD_DEVUI` on. A missing `thirdparty/imgui` now names both options.
- `editor::Editor` is built on a `devui::Overlay`; its public API is unchanged. `ProfilerSample`, `ProfilerHistory`, `ProfilerSummary`, `Summarize`, `SlowestFirst` and `CountsByPopulation` moved to `devui/profiler.hpp`; `editor/profilerpanel.hpp` still provides them in `engine::editor`.

## [0.15.0] - 2026-12-08

### Added
- **Tangle Run's editor has a sample data table**: `tangle_run_editor` loads `game/assets/data/effects.json` and `pickups.json` (two tiny tables, one referring to the other) so the **Data tables** panel, with its Edit mode, can be tried without a game of your own. The game itself does not read them.
- **A draw list for screens** (`graphics::DrawList`, `Renderer2D::Screen()`, `ui::AddPanel`, [docs/ui.md](docs/ui.md)): boxes, nine-patch panels, sprites and text for the screen that last one frame, drawn in logical screen pixels with the entities by layer, with clips. A menu, HUD or battle screen no longer needs an entity per box. `BatchSettings::screen` carries it to `DrawBatch`.
- **Sprites by name from several sheets** (`graphics::SpriteLibrary`, `LoadSpriteFiles`, [docs/pixel-sheets.md](docs/pixel-sheets.md)): add sheets in order, a later sheet's sprite replaces an earlier one of the same name, and the library packs one atlas and gives each sprite's region, animation `Clip` or `Sprite` by name. `Source(name)` says which file set it. `Add(name, image, frames)` takes sprites made in code.
- **A stock font with lower-case letters** (`graphics/stockfont.hpp`, [docs/ui.md](docs/ui.md)): `MakeStockFont()` gives an atlas and `BitmapFont` for the 94 printable ASCII characters in a 5 x 7 face with descenders, and `StockFontSheet()` the same as a `PixelSheet` to pack with a game's own sprites, so a new game shows text before it draws a font.
- **Wandering characters** (`grid::Wander`, `WanderSystem`, `UpdateWanderers`, [docs/tilemap.md](docs/tilemap.md)): a `GridActor` with a `Wander` stands for a random pause, steps in a random direction and repeats, staying within a radius of home, on or off given tile flags, or by a rule of the game's own. Seeded, so walks repeat. `Wander` is a registered component, so it can be set in the editor.
- **Editor: `TileLayerTool()` takes its tile count from the layer's tileset**, so the palette grows with the sheet and a game no longer passes a number. `TileLayerTool(n)` still fixes the count. `GridTool::paletteOf` (and `PaletteOf(tool, world)`) lets any grid tool's palette depend on the scene; `WithMapObjects` follows it.
- **Content check** (`engine::content`, [docs/content-check.md](docs/content-check.md)): `CheckMaps` finds warps to maps or spawn points that do not exist or land on a wall, characters, spawn points and warps outside the map or in a wall, repeated spawn point names, places the player cannot walk to, and maps nothing leads to; `CheckText` and `CheckTableText` find characters the font lacks; `CheckSheets` reports sheet manifests that do not load; `Validator` runs a game's own checks with them. `EditorGameConfig::contentCheck` adds a **Check content** button to the Issues panel.
- **`NextState<T>::SetAll(value)`** replaces the whole state stack in one request: the top value and every value pushed beneath it exit, top first, then the new value is entered. Leaving a pushed menu for the title no longer takes a pop, a wait and a set.
- **Editor: edit data tables.** The Data tables panel's **Edit** button makes the cells text boxes, with Add row, Duplicate, Delete, move up and down, Save and Revert. Save checks the table with its schema, writes the file one row to a line (fields the schema doesn't know are kept, and a file saved without changes is unchanged), and loads the tables so references between tables are checked. A row that another table refers to can't be deleted or renamed. `TableEdit` (`editor/tableedit.hpp`) does the work without a window.
- **`data::SchemaToJson` / `SchemasToJson`** export a table's fields, types, limits and references as JSON for outside tools, and `data::FormatTableFile` / `WriteTableFile` write a table file one row to a line. `Column` gains `kind` (`ColumnKind`) and `TableBase::Columns()`.

### Changed
- **Editor: what went well goes to the Console, not the menu bar.** "reloaded the data tables", "saved <table>", "saved prefab", "applied to prefab" and "the content check found no problems" are now Info lines in the Console instead of red text that stayed in the menu bar. A problem still shows in the menu bar until the next action, and is also written to the Console once as a warning.

### Fixed
- **Builds with MSVC 14.51**: braces added to the `std::array` initialisers that C5246 turned into errors under `/Wall /WX` (`grid/pathfinding.cpp`, `input/names.cpp`).
- **The editor sample in [docs/new-game.md](docs/new-game.md)** declares `int main(int, char**)`, as SDL's `main` handling needs, so it links.
- **`ENGINE_SCREENSHOT_DIR` defaults to empty when the engine is fetched by another project**, so F9 no longer writes into the engine's source in the game's build tree. The engine as the top-level project is unchanged.
- **Visual Studio solution folders** (`Engine`, `ThirdParty/...`) are set when the engine is fetched by a game too, not only when it is the top-level project.
- **Editor: Console panel no longer trips an ImGui cursor-boundary error** (#190).

## [0.14.0] - 2026-12-04

### Changed
- **Tangle Run: eaten enemies find their way back into the house.** They steered by straight-line distance to the house and got stuck against the walls below it (for example in the corridor under the house). They now follow the shortest path (`SteerAlongPath`).
- **Tangle Run draws its walls as one `TileLayer`** instead of one sprite entity per wall (the game and the editor's Play; the editor viewport and the scene files are unchanged). The wall tiles are one strip in the atlas, `SpriteClips::wallStrip`, used as the layer's `Tileset`.

### Added
- **Jingle bus with music ducking** (`Bus::Jingle`, `AudioDevice::SetDuck`, [docs/audio.md](docs/audio.md)): while a jingle plays the music drops to a set level and swells back after. Per-bus volumes already existed (`SetBusVolume`); the Jingle bus has its own.
- **Optional terms in queries**: `registry.Each<Position, Optional<Velocity>>(...)` visits every entity with a Position and gives a `Velocity*` (null where missing). An optional term never narrows the query or creates a pool, and mixes with `Without`.
- **Grid pathfinding and line of sight** (`grid/pathfinding.hpp`, [docs/tilemap.md](docs/tilemap.md)): `FindPath` (A* over the map's flags, with actor avoidance and a search budget), `CellsInFacing`, `SeesInFacing` and `HasLineOfSight`.
- **Editor: Data tables panel.** `EditorGameConfig::dataTables` and `dataFolder` add a read-only grid of every table with a row filter, hot reload about once a second, and load problems in the Issues panel. `DataTables::TableAt` lists the tables.
- **Editor: warps, spawn points and NPCs on tile maps.** `WithMapObjects(TileLayerTool(...))` adds Warp and Spawn point to the palette and draws markers with a facing arrow for warps, spawn points and grid actors. `GridTool` gains `markers`.
- **Editor: layer list and properties overlay for tile maps.** `TileLayerTool` lets the Viewport choose which `TileLayer` to paint and draws the cells' flags (solid, water, ledge, game flags) over the map. `GridTool` gains `overlays` and `layers`/`selectedLayer`/`selectLayer` for other tools.
- **Input actions and rebinding** (`engine::input::ActionMap`, [docs/input-actions.md](docs/input-actions.md)): named actions with several keys, pad buttons and pad directions each (one input can serve several actions), `Held`, `Pressed`, `Released`, `HadPress` and `Repeated` (hold-to-repeat for menus, with a delay and an interval), `ActionsUsing` to spot a clash, and bindings saved to and loaded from JSON by action name (`ToJson`, `FromJson`, `Save`, `Load`), so a game that adds an action keeps its players' other bindings. `KeyName`, `FindKey`, `PadButtonName` and the like (`input/names.hpp`) give the names files use. Tangle Run's `game::Controls` now sits on it, unchanged to its callers.
- **Typed data tables** (`engine::data`, [docs/data-tables.md](docs/data-tables.md)): `Schema<T>` describes the fields of a row struct (required, min and max, `refTable` for a string or list of strings naming rows of another table, and `Check` for a whole row), `Table<T>` reads rows by id from `{ "rows": { id: {...} } }`, and `DataTables` loads a folder of them all or nothing, checks the references between tables, reports every problem as `ecs::Issues` with a path such as `monsters.embat.hp`, and reloads when a file changes (`ReloadIfChanged`, `Generation`). Lists of strings are now a field type (`FieldCodec<std::vector<std::string>>`).
- **Sequencer and tweens** (`engine::sequence`, [docs/sequencer.md](docs/sequencer.md)): `Sequencer` runs a queue of timed steps (`Wait`, `WaitUntil`, `Call`, `Tween`, `Together`) with time carried from step to step, `Skip` and `Clear`, drained by `SequencerSystem` when one is a resource. `Ease` gives nine easings (`ApplyEase`, `EaseBetween`), and `TweenPosition`, `TweenRotation` and `TweenScale` move an entity's `Transform` and quietly stop if it is destroyed.
- **Structured saves** (`engine::save`, [docs/saves.md](docs/saves.md)): versioned JSON save files with `meta` for a slot picker, `Migrations` that upgrade old versions step by step, slots (`SlotPath`, `ListSlots`, `DeleteSlot`), an atomic write that keeps the last good save as `.bak` and loads it if the main file is bad, a refusal to touch saves from a newer game, and `SaveEntities` / `LoadEntities` to keep registered entities through the scene serialiser.
- **Maps, warps and persistent entities** (`engine::maps`, [docs/maps.md](docs/maps.md)): `MapOwner` and `Persistent` decide what a map change removes (`DespawnMap`, `DespawnAllMaps`); `Warp` and `SpawnPoint` place doors and arrival points (registered, so scenes and the Inspector see them); `WarpTrigger` marks the actor that takes them. `MapTransition` with `WarpSystem` and `MapTransitionSystem` fades out, calls the game's load function while the screen is covered, places the actor with `PlaceActor` and fades in, ignoring requests while busy.
- **State stack** ([docs/state-stack.md](docs/state-stack.md)): `NextState::Push` and `Pop` put a state value over another, which stays alive beneath (not exited), and bring it back. New `AddOnPause` and `AddOnResume` hooks, the `InStateOrBeneath` run condition, and `State::beneath`, `Depth` and `IsOrBeneath`. `Set` is unchanged and replaces only the top value; a request of any kind replaces an earlier one in the same update.
- **Screen fades** (`graphics/screenfade.hpp`, `Renderer::FillScreen`): `ScreenFade` is a pure fade-to-colour resource (`FadeOut`, `FadeIn`, `Update`, `Alpha`), drawn over the finished picture. Tangle Run uses it so that every change of screen (title, options, help, game, level transition, game over) fades out to black, changes screen, and fades back in (0.25 s each way; `ScreenChange`, `ScreenChangeSystem`). Off by default, so tests and the editor's Play still change screens at once.
- **Dialogue, choice menu and text markup** ([docs/dialogue.md](docs/dialogue.md)): `graphics::ParseMarkup` reads `{c:RRGGBB}`, `{p:secs}`, `{pg}` and `{{` tags; `Text` gains `markup` and `visibleBytes` (per-glyph colours and a partial reveal in `DrawBatch`, both registered). `ui::Dialogue` paginates text into box-sized pages and reveals each with a typewriter (rate, free spaces, pauses, skip, page turn on confirm), and `ui::ChoiceMenu` is a one or more column choice list steered by `PickFocusNeighbour`, with wrapping and disabled choices.
- **UTF-8 text and fonts** ([docs/pixel-sheets.md](docs/pixel-sheets.md)): `core/utf8.hpp` decodes UTF-8 (invalid input becomes U+FFFD, one per bad byte), counts and encodes it. `BitmapFont` is now keyed by code point (`SetGlyph`/`Glyph`/`GlyphOrPlaceholder` take a `char32_t`; the `char` versions still work for ASCII), and layout, wrapping, `TextWidth`, `MeasureText` and alignment count characters instead of bytes. Font sheets can name a glyph by the character or as `U+XXXX` (`graphics::GlyphNameCodePoint`), so Latin with accents, Greek and Cyrillic fit. Behaviour change: a byte of 128 or more used to be skipped by `Glyph` and drawn as the placeholder; UTF-8 text now draws the right glyph if the font has it.
- **Animation by facing, y-sorting and frame events** ([docs/tilemap.md](docs/tilemap.md)): `grid::GridActorAnimations` and `GridActorAnimationSystem` pick an idle, walk or run clip for the way an actor faces (with an option to mirror left from right); the `YSort` component and `TileLayer::ySort` draw things in order of their bottom edge within a layer; `graphics::AnimationSystem` publishes `AnimationFrameChanged` events, for footstep sounds.
- **Camera follow with bounds** (`graphics/camerafollow.hpp`, [docs/tilemap.md](docs/tilemap.md)): `FollowCamera` keeps the view on a point inside a world rectangle, centres a map smaller than the view, optionally trails with a frame-rate independent smoothing, and rounds to whole pixels. `tilemap::MapBounds` gives a map's rectangle and `grid::ActorCentre` an actor's middle.
- **Tile-step movement** (`engine::grid::GridActor`, [docs/tilemap.md](docs/tilemap.md)): a character that moves one cell per request with facing, speed and run speed, blocked by solid and water tiles, one-way ledges, the map edge and other solid actors, with bump and arrival reporting, `CellInFront`, and its Transform slid along each step. `UpdateGridActors` / `GridActorSystem` run it; `tilemap::FindMapGrid` gives the map origin and tile size.
- **Tile maps** (`engine::tilemap`, [docs/tilemap.md](docs/tilemap.md)): `Tileset` (a picture of equal tiles, the tile size as data, flags per tile) and `TileLayer` (a whole layer of tile numbers in one array, with its own draw layer). `DrawBatch` draws only the cells in view, `CellFlags` reads solid, water, one-way and game flags from the layers that count, and both components are registered, so scenes and the Inspector see them. `FieldHints::bulk` keeps a long array out of the Inspector, and the type registry can save a `std::vector` of integers. The editor gets `TileLayerTool`, a ready-made grid brush for a `TileLayer`.
- **Starting a new game**: [docs/new-game.md](docs/new-game.md) walks through a game in its own repository, built on a tagged release with the editor; checked by building a throwaway project outside this repo. The missing-imgui message now says to add `thirdparty/imgui` to `GIT_SUBMODULES` when fetched.
- **Console click-to-source**: `core::Log`, `LogDebug`, `LogInfo`, `LogWarning` and `LogError` take a defaulted `std::source_location`, and `LogRecord` gains `file` and `line` (new `LogAt` logs with a location given by hand, used for SDL messages). In the editor, clicking a Console message shows where it was logged, with Open and Copy path; `AddConsolePanel` takes an optional opener. Existing calls compile unchanged.
- **Per-system timings in the editor Profiler**: a Systems table, shown while Play runs, with each system of the played game, its phase and smoothed time, slowest first. `AddProfilerPanel` takes an optional scheduler function.
- **Game starts on the Build settings startup scene**: Tangle Run reads `build.json` beside its executable and plays the chosen maze scene first; without one it starts on `level1`.
- **Editor Game panel**: a second view that shows the playing game with its own mouse and keys while the Viewport keeps showing and editing the scene. The Viewport strip gains Gizmos and Grid lines toggles.
- **Editor game extensions**: `EditorGameConfig` (and `PanelState`) take per-component Inspector widgets, commands in the Inspector's component menu and the Hierarchy's entity menu, and a menu callback, so a game can extend the editor in C++ from its registration block.
- **Editor tile tools beyond the brush**: line, rectangle, filled rectangle and flood fill with a palette brush or the eraser, and Copy and Stamp for a rectangle of cells. A game's `GridTool` gains an optional `kindAt` (needed for Fill, Copy and Stamp); Tangle Run's maze painter supplies it.
- **Prefabs (basic)**: `ecs::PrefabInstance` (registered with the engine components) marks the root of a copy of a prefab. In the editor, Edit > Prefab saves the selected tree to the assets folder's `prefabs` folder, applies a copy back to its prefab, or reverts it; the Assets panel has a Prefabs tab, and dragging one onto the Viewport puts a copy in the scene.
- **Editor rotate and scale gizmos**: a Move / Rotate / Scale tool choice above the Viewport (W, E, R). Rotate is a ring that turns the selection; Scale has axis squares and a uniform centre square, turned to the shown entity. Snap rounds to 15 degrees and 0.25.

### Changed
- **Tangle Run's How to Play list uses text markup** (colour tags on the control names and scores), and its font gains the comma and apostrophe, which were drawn as gaps.
- Editor picking, box select and the selection outline now follow an entity's rotation and scale (they used the unturned box), and moving a child of a turned or stretched parent follows the pointer along the parent's axes.

## [0.9.0] - 2026-11-24

### Added
- **Editor Build settings panel**: pick the scenes to ship and a startup scene, then Package (or Package and run) the game executable with its assets and a `build.json` manifest into an output folder. Windows only for now (`AddBuildSettingsPanel`).
- **Editor Profiler panel**: a frame-time graph of the last 240 frames with the update share, average and worst frame time, FPS, the entity count, and a table of entities per component (biggest first, empty ones hideable), with Pause and Clear. Frames are recorded only while the panel is open. `AddProfilerPanel`, `ProfilerHistory`, `Summarize`. Per-system timings are not included.
- **Rotation and scale**: `Transform` and `LocalTransform` gain `rotation` (degrees, clockwise on screen, default 0) and `scale` (`graphics::Scale`, default 1, negative mirrors). `UpdateWorldTransforms` composes them down the parent chain, children following their parent as one body, and `DrawBatch` turns and stretches shapes and sprites about the centre of their box (`position` stays the top-left of the unturned box, and a parent turns its children about the parent's centre) (a circle with unequal scales becomes an ellipse; culling uses the turned box). Text ignores both, and `Interpolation` still blends position only. Both are registered for scenes (`FieldCodec<Scale>`); scenes without the fields load unchanged. New `graphics::TransformPoint`. Existing games draw as before, but code that builds a `Transform` or `LocalTransform` with positional initializers should name `.position` instead. Needs a new engine tag.
- **Drag and drop from the editor's Assets panel**: drag a sprite onto the Viewport to make an entity (Name, Transform, Sprite) centred on the pointer, onto a Sprite `source` or an asset String field in the Inspector to set it, and a scene from the new **Scenes** tab onto the Viewport to open it. Each drop is one undo step.
- **Editor Console panel**: shows the messages logged through `core::Log` with a button and count per level, a text filter, Clear, Copy (the shown lines to the clipboard), right-click *Copy line*, and auto-scroll. `core::SetLogHistoryCapacity`, `core::LogHistory` and `core::ClearLogHistory` keep the last messages in memory for any viewer (off until a capacity is set). While a `LogSession` runs, messages below `LogConfig::minimumLevel` are not kept.
- **Asset thumbnails and import settings in the editor**: the Assets panel's Sprites tab can show a grid of pictures, and selecting a sprite shows it with its frame lines and its import settings (cell size, frames, and the rectangle of a region) to edit and Apply back to the `.sheet` line; an edit that would not load is refused. Filter mode and pivot are not settings yet (the manifest has no such fields)
- Editor: a translate gizmo in the Viewport (X and Y arrows and a free-move square at the middle of the selection).
- **Inspector multi-edit**: with several entities selected, a field edit, *Add component* and component removal apply to every selected entity that has the component. Fields that differ across the selection show `-` or an orange tint. One edit is one undo step.
- The editor's panels dock: drag a panel by its title into an edge or onto another panel to tab it, and the layout is saved with the rest of the panel positions. The first run (and **Panels > Reset layout**) uses a default arrangement: Hierarchy left, Viewport in the middle, Inspector and Scene right, Assets and Issues along the bottom. `Editor::SetPanelDock` sets a panel's default area. ImGui is now the `v1.92.9b-docking` tag.
- **Sprite source picker in the editor**: the Sprite component's `source` has a *picture* list of sprite names in the Inspector (`EditorGameConfig::spriteRect` gives the atlas rectangle of a name). The scene format is unchanged.
- **Editor asset browser**: an Assets panel lists the sprites, fonts and sounds under the assets folder, and a String field marked with `FieldHints::assetKind` is picked from that list in the Inspector. `ClipName` uses it, and now also accepts every sprite name of `sprites.sheet` (`button_hover` as well as the older `buttonHover`).

### Changed

- **Screenshot key is F9, not F12**: Windows reserves F12 for debuggers, so with Visual Studio attached it broke into the debugger. `Application::SetScreenshotKey` still picks another key.

### Added

- **Headless screenshots**: `--screenshot-after N` and `--screenshot-dir PATH` on `game.exe` and `tangle_run_editor.exe` save one frame and exit (exit code 1 if it could not be saved). New: `graphics::ParseScreenshotArgs`, `ScreenshotArgWidth`, `Application::SetScreenshotAfter` and `SetScreenshotArgs`. See [docs/screenshots.md](docs/screenshots.md).

- **Screenshots**: F9 saves a PNG of the game at its logical size (the whole window, panels included, with the editor overlay) to the repository's `screenshot/` folder in development builds, or `screenshots/` next to `log.txt` otherwise. New: `Renderer::ReadWindowPixels` and `ReadLogicalPixels`, `Application::SetScreenshotFolder`, `SetScreenshotKey` and `RequestScreenshot`, `Game::Screenshot()` with `ScreenshotRequest` and `ScreenshotResult`, and `graphics/screenshot.hpp`. See [docs/screenshots.md](docs/screenshots.md).
- **Scene settings**: an optional `settings` object in a scene file (camera position and zoom, background colour) as `ecs::SceneSettings`, a **Scene** panel in the standalone editor to edit it, and Tangle Run applies it.
- **`FieldHints::choices`** for a String field: the Inspector shows it as a list to pick from (used by `ClipName` in Tangle Run).
- **Inspector search** for components and fields, and *Copy values* / *Paste values* on a component's header (a paste only applies to the same component type).
- **Restart** (F6) next to Stop in the standalone editor, and a message when the game quits itself during Play.
- Autosave and crash recovery in the standalone editor: unsaved changes are written to `EditorGameConfig::autosaveFolder` every minute, and opening a scene with a newer autosave offers to restore it.
- An Issues panel in the standalone editor lists all the problems and warnings, with paths, from the last open, save or Play start.
- `tangle_run_editor <scene>` opens that scene from the scene folder at start (`EditorGameConfig::openOnStart`).
- The standalone editor remembers the panel layout and the last scene between runs, and the Scene menu has Open recent (`Editor::SetLayoutFile`, `EditorGameConfig::recentFile`).
- Copy and paste of entities in the standalone editor (Ctrl+C, Ctrl+V and the Edit menu): the selection and everything under it goes to the clipboard as scene JSON and can be pasted into any open scene (`CopyTrees` and `PasteTrees` in `editor/entityops.hpp`).
- Multi-select in the standalone editor: Ctrl or Shift click in the Hierarchy and the Viewport, a drag box in the Viewport, and move, nudge, Delete and Duplicate on the whole selection. `PanelState` gained `extra`, `All`, `Select`, `Toggle` and `Prune`; `DeleteSelection`, `DuplicateSelection` (`editor/entitypanels.hpp`) and `EntitiesInBox` (`editor/viewport.hpp`) are new.

- Moving entities in the editor's Viewport: a Snap toggle and grid size, Ctrl to flip snapping and Shift to lock an axis while dragging, and arrow-key nudging (Shift for a grid step). `DragTarget`, `MovablePosition`, `SetMovablePosition` and `UnitsPerPixel` in `editor/viewport.hpp`.

- Picking in the editor's Viewport now covers `Text` and `NinePatch` entities, and selecting an off-screen entity in the Hierarchy scrolls the Viewport to it.

- The game now loads its maze from `scenes/level1.json` (`LoadMazeScene`) and `game/assets/mazes/level1.txt` is removed, so the scene is the only source of the layout. `maze_to_scene` stays as an import tool for new levels written as text.

- The HUD of a maze scene is scene data: `level1.json` now holds the three labels and the five `HudText` fields (registered, with sample text so the editor shows the layout), written by `maze_to_scene` through `SpawnHudScene`. A game started on a scene uses them instead of spawning its own HUD (`HasSceneHud`, `ScopeSceneHud`).

- A tile brush in the standalone editor's Viewport for grid scenes: `GridTool` (`editor/gridtool.hpp`, `EditorGameConfig::gridTool`), a palette with Select and Erase, a grid overlay, and click-and-drag painting with undo; `CellAt` and `CellLine`. Tangle Run uses it for maze scenes (`PaintMazeTile`, `EraseMazeTile`, `MazePaletteNames`). `EditorGameConfig::onPlay` now returns what is wrong with the scene, which stops Play and is shown in the menu bar.

- Play in the standalone editor on a maze scene (`level1.json`) starts Tangle Run on that maze (`AdoptSceneMaze`), and the Viewport shows the maze. `EditorGameConfig::onPlay` is the hook for a game to start itself on what a scene holds.

- The maze as scene entities (`game/include/mazescene.hpp`): `MazeLayout`, `TileCell` and the tile tags, `BuildTileMap` (the same rules as the text format), `SpawnMazeScene`, `PlaceMazeTiles` and `ResolveMazeTiles`, the `maze_to_scene` converter, and `game/assets/scenes/level1.json`. 

- The mouse works in the standalone editor while playing (a button already held when Play starts stays with the editor): the pointer over the Viewport is mapped into the game's screen (`PlayMouse`), so buttons and other mouse UI can be used in Play. Hold Ctrl to zoom or pan the view during Play.

- Keyboard shortcuts in the standalone editor: Ctrl+S (Save), Ctrl+Shift+S (Save as), Ctrl+N (New), Ctrl+D (duplicate the selected entity), Delete (delete it and everything under it) and F5 (Play or Stop), shown in the menus.

### Changed

- In `tangle_run_editor`, Play uses the scene files in the source folder the editor saves to, so an edited screen shows in Play without a rebuild.


- `tangle_run_editor` opens and saves scenes in the source folder `game/assets/scenes` (falling back to the copy next to the executable if it is missing), so saved scenes persist across rebuilds and show up in git. The game itself still loads from the executable folder.

- Tangle Run's title, how-to-play, options, name entry, level transition and pause screens are laid out by scene files in `game/assets/scenes/` (the game's own change; see `docs/screens.md`), so they open and play in the editor. They look and behave as before.

## [0.8.0] - 2026-11-19

### Added

- Undo and redo in the standalone editor (Edit menu, Ctrl+Z, Ctrl+Y): each finished change is a step, kept as the scene text; `EditorGame::Undo`, `Redo`, `CanUndo` and `CanRedo`.
- A Viewport panel in the standalone editor: the game is drawn into a render target and shown with zoom and pan, click-to-pick (`PickEntity`, `EntityScreenRect`) and a selection outline, and drag to move (`MoveEntity`). `Renderer::CreateRenderTarget` and `SetRenderTarget`, and `Editor::SetPanelSize`.
- `EditorGame` (`editor/editorgame.hpp`): the standalone editor, with an edit world and a play world, a Scene menu (New, Open, Save, Save as, unsaved-changes prompt) and Play/Stop that runs a copy and discards its changes. `tangle_run_editor` runs it by default; `--overlay` gives the old F1 overlay. `Editor::SetMenuBar` lets a host add to the menu bar, and `AddEntityPanels` can take a function that returns the current world.

## [0.7.0] - 2026-11-19

### Added

- An optional editor overlay: Dear ImGui as a submodule (`thirdparty/imgui`), the `engine::editor` library, and `tangle_run_editor`, all behind `ENGINE_BUILD_EDITOR` (off by default). F1 shows the overlay. `Application::SetEditorHost` and `EditorHost` (`application/editorhost.hpp`) are the hook, and cost nothing without a host. See `docs/editor.md`.
- Editor panels: `AddEntityPanels` adds a Hierarchy (tree, filter, drag to reparent, add child, duplicate, delete) and an Inspector (component fields as widgets from the type registry, add and remove components). `editor/entityops.hpp` has the operations behind them.
- `RegisterEngineComponents` also registers `Text` and the UI components (`NinePatch`, `Hitbox`, `Interactable`, `FocusOrder`, `ScrollView`), so a scene can hold a screen's layout.

### Changed

- Tangle Run's UI demo screen is laid out by `game/assets/scenes/uidemo.json` instead of spawn code (the game's own change; see `docs/scenes.md`).

## [0.6.0] - 2026-11-19

### Added

- `ecs::TypeRegistry` (`ecs/typeregistry.hpp`): component types described at run time, with a name and fields, that save to and load from `core::JsonValue`. One explicit registration block per component; `FieldCodec<T>` says how a field type is written (built in: bool, integers, floats, `std::string`, `Entity`, `std::vector<Entity>`, enums by name, and `Color`, `Position`, `PixelRect`). Entities are written as ids through `IEntityIds`, and problems come back with a JSON path. Opt-in: `Registry` is unchanged.
- `ecs::Name`, and `ecs::RegisterEngineComponents` for the engine's own components.
- `ecs::SaveScene`, `LoadScene`, `SaveSceneFile` and `LoadSceneFile` (`ecs/scene.hpp`): entities and their registered components as JSON (format 1), with scene-local ids remapped on load, `name` and `parent` keys, errors with JSON paths, unknown components as warnings, and a failed load undone whole. See `docs/scenes.md` and ADR 0004.
- `Registry::AllEntities()`, every live entity in order of id.
- `AudioDevice::Update()`, called once a frame by `Application`, releases music tracks that have finished fading out
  (they were only released by the next `PlayMusic` or `StopMusic`), and `FadingTrackCount()`.
- `audio::DecodedSizeAllowed` and `kMaxDecodedSoundBytes`: `LoadSound` refuses an Ogg that would unpack to more than
  256 MB of samples, checking its length before decoding it.
- `VoiceState::usable`: `ChooseVoice` never picks a voice whose stream could not be made.

### Fixed

- `PlayMusic` with no audio device now says "no audio device" in `error` instead of an empty string.
- A music fade request is one atomic word, so the audio thread can't read half of one request and half of the next.

### Changed

- Tangle Run now uses what Phases 10 to 12 added to the engine. Its menus (title, options, pause) are UI panels and
  buttons that the mouse can hover and click, and a new HOW TO PLAY screen is a scroll view. Sound effects play on the
  effects bus with priorities (the death wail and level fanfare are never cut off by pellet ticks, which vary a little in
  pitch), there is looping Ogg music with fades, and the options gain MUSIC and VOLUME. The enemies' random turns come from
  `engine::core::Random` instead of `std::mt19937`.

## [0.5.0] - 2026-11-19

### Added

- `audio/soundfile.hpp`: `LoadSound(path)` returns a `SoundResult` (the `Sound`, or an error message; a bad file never
  crashes). `.wav` goes through `SDL_LoadWAV` and `.ogg` through the vendored stb_vorbis (`thirdparty/stb_vorbis`, built
  without the engine's warning flags). The `Sound` keeps the file's own sample rate and channel count.
- `audio::Sound` gains `sampleRate` and `channels` (defaults match `Synthesize`: mono, 44.1 kHz) and `Frames()`.
- `audio/mixing.hpp` (no SDL): `Bus` (`Music`, `Sfx`, `Ui`), `PlayOptions` (bus, volume, pitch variance, priority) and the
  mixer's decisions as pure functions: `ChooseVoice` (free voice, else the oldest of the lowest priority), `VoiceGain`,
  `PitchRatio`, `Crossfade`, `FadeGain` and `EqualPowerFade`.
- `AudioDevice::Play(sound, PlayOptions)`, `SetBusVolume`, `SetMasterVolume`, and music: `PlayMusic(path, fadeSeconds, error)`
  and `StopMusic(fadeSeconds)`. Music streams Ogg Vorbis from memory on the audio thread (`audio/music.hpp`, `MusicTrack`),
  loops without a gap and crossfades on an equal-power curve. See [docs/audio.md](docs/audio.md).

### Changed

- `AudioDevice` opens a stereo device and gives each voice the sound's own format, so SDL resamples and remixes it. Mono
  sounds play on both sides as before.
- `AudioDevice` has 32 voices instead of 8, and a new sound when all are busy replaces the oldest of the lowest priority
  (or is dropped if every voice matters more) instead of the next in turn.

## [0.4.0] - 2026-11-19

### Added

- `graphics/display.hpp`: display settings. `DisplaySettings` (window mode `Windowed`, `Borderless` or `Fullscreen`, size, VSync,
  frame cap, `Scaling::Integer` or `Fit`), asked for through the `DisplayRequest` resource and reported in `DisplayInfo`,
  which `Application` applies and refreshes after each frame through the new `Game::Display()` hook (`ScheduledGame`
  implements it from the world's resources). `Window::SetMode` and `Resolutions`, `Renderer::SetScaling` and `SetVSync`, and a
  frame cap in the main loop for when VSync is off. `ApplicationConfig` gains `scaling`, `vsync`, `frameCap` and
  `maxUpdatesPerFrame`; `Renderer`'s constructor takes an optional `Scaling`. Pure helpers `Presentation`,
  `NormalizeResolutions`, `FrameDelaySeconds` and `Sanitized`. See [docs/display.md](docs/display.md).
- `core::FixedTimestep::SetMaxUpdates`: limits the updates one frame runs and drops the backlog beyond it, so a slow frame at a time
  scale above 1 can't spiral. `Application` sets it to 15 by default (what a stall gets at normal speed).
- Tangle Run: DISPLAY and SCALING options, saved with the other settings.
- `input/gamepad.hpp`: gamepads. `PadButton` named by position, `PadFamily`, `Gamepad` with latched edges, circular deadzones and
  stick-as-direction helpers, and `Input::pads` (four slots), `Input::lastUsed` and `Device`. `Application` handles hotplug.
  See [docs/gamepad.md](docs/gamepad.md).
- `ui::PickFocusNeighbour`: `UiFocusSystem` moves `Focused` by d-pad or left stick and clicks on South;
  `ScrollView::padSpeed` lets the right stick scroll a focused view.
- Tangle Run: pad bindings in `Controls` (South confirms, Start and Back pause, d-pad and left stick move), and a UI demo
  screen that is fully navigable by pad with hints for the pad family in use.

## [0.3.0] - 2026-11-19

The JSON and random number work (Phase 10) and the UI work (Phase 11) of the roadmap in one release: there is no 0.2.0. Games moving from 0.1.0 should read the **Breaking** entries under Changed first.

### Added

- `core/log.hpp`: `LogSession` and `Log`/`LogInfo`/`LogWarning`/`LogError` write timestamped, levelled
  messages to a log file (the previous run's kept as `log.old.txt`) and, in Debug builds, the console.
  SDL's log is routed through it. The game logs to `log.txt` next to its save file.
- `core/json.hpp`: `JsonValue`, `ParseJson`, `LoadJson`, `FormatJson` and `WriteJson`. Objects keep their key
  order, integers are stored as `int64_t` apart from doubles, parse errors give a line and column, and nesting
  is capped at 64 levels. Phase 10 of the roadmap.
- `core/files.hpp`: `WriteFileAtomic`, the temporary-file-then-rename write that `WriteSaveData` and
  `WriteJson` share.
- `core/random.hpp`: `Random`, a PCG32 generator that gives the same numbers on MSVC, GCC and Clang (no `<random>`
  distributions). `Range` has no modulo bias, and there are `Unit`, `Chance`, `Shuffle`, `PickWeighted`, `Fork(name)`
  for independent named streams, and `State()` for saving a run mid-way.
- `engine::core`: the SDL-free part of the engine (ECS, `core/`, input types, draw batching, fonts, sheets), for
  headless tools. It has no SDL include path, so using SDL there fails the build. The platform (SDL window, renderer, audio, image files,
  application loop, debug panel) is `engine::platform`, which links `engine::core` publicly; a game links just that. Tests split the same way:
  `engine_core_tests` (no SDL) and `engine_tests` (platform).
- `core/sdllog.hpp`: `RouteSdlLog()` sends SDL's log through `core::Log`.
- `input/input.hpp`: `input::Input`, everything the player does in one update (the keyboard, and `typed`, the UTF-8 text
  typed since the last update, for name fields). `Application` owns one and fills it from SDL; tests build one by hand.
- `input::Key` now has the keys a PC game needs: A to Z, `Num0` to `Num9`, F1 to F12, Tab, Backspace, Delete, Home, End,
  PageUp, PageDown, Shift, Ctrl and Alt (left and right count as one). They are one table, `ENGINE_KEY_LIST` in
  `input/keys.hpp`, which also builds the SDL scancode map, so a new key is a one-line change.
- `input/mouse.hpp`: `input::Mouse`, at `Input::mouse`: the pointer position in logical pixels (letterboxing is already
  undone), `inside` the logical area, wheel notches, and Left, Right and Middle buttons with `IsDown`/`WasPressed`/
  `WasReleased` edges that work like the keyboard's (a press and release inside one update still counts as a click).
- `graphics/font.hpp`: `WrapText` (breaks at spaces, long words by characters, `\n` respected) and `MeasureText` (wrapped
  width and height). `Text` gains `wrapWidth` (0 for none) and `align`, so the draw batch wraps and aligns each line
  itself. A character with no glyph draws as `BitmapFont::placeholder`, or the font's `?`, instead of vanishing (spaces
  and control characters stay gaps).
- `graphics::Camera` gains `zoom` (whole numbers; sprites, text and shapes come out that many times bigger about `position`),
  `offset` (screen shake that isn't zoomed), `WorldToScreen`, `ScreenToWorld`, `ViewSize`, and `FocusOn(camera, point, zoom)`.
  The `ScreenSpace` tag (`graphics/screenspace.hpp`) makes an entity ignore the camera; its children, through
  `ecs::Parent`, inherit it, so a HUD panel needs one tag. A `Text`'s `wrapWidth` is in world units, so it zooms too.
- `graphics/clip.hpp`: the `ClipRect` component confines an entity and its descendants to a rectangle of screen pixels; nested
  clips intersect and things wholly outside are culled. `DrawBatch::Runs()` splits the indices wherever the clip changes (in
  layer order, so a clip never reorders what is drawn), and `Renderer2D` sets SDL's clip rect once per run. `Sprite` gains
  `width` and `height` to stretch a picture to a size (0 keeps its own), for panel pieces and bars.
- `ui/`: mechanisms for screens, with no look of their own. `Hitbox` and `Interactable` give `Hovered`, `Pressed` and a
  `Clicked` event (press and release on the same enabled entity; the top-most hitbox by layer wins, blocking panels hide
  what is under them, and clipped-out parts don't count, in world or screen space). `PointerState::clickConsumed` lets a world
  click, like placing a tower, skip a click the UI took. `FocusOrder` and `Focused` give Tab and Shift+Tab navigation,
  `NinePatch` draws a stretchable panel from nine child sprites (`NinePatchLayout` is the pure part), and `ScrollView` scrolls
  its content child by wheel or drag, clamped. Systems: `UiPointerSystem`, `UiFocusSystem`, `ScrollViewSystem`,
  `NinePatchSystem` (which also destroys the pieces of a nine-patch whose entity is gone). Phase 11 of
  see [docs/ui.md](docs/ui.md).
- `Game::ShowSystemCursor()` (default `true`): return `false` to hide the operating system's mouse pointer while the game draws
  its own. `Application` applies it each frame and restores the pointer on exit.
- Tangle Run: a UI demo screen (OPTIONS, then UI DEMO) with a nine-slice panel, three buttons, a clipped list of 30
  wrapped rows that scrolls by wheel or drag, and a cursor sprite; the new art is in `sprites.txt` and its PNG sheet.

### Changed

- **Breaking:** `Game::Update` and `ScheduledGame::Update` take `const input::Input&` instead of `const input::Keyboard&`, and
  `ecs::FrameContext::keyboard` is replaced by `ecs::FrameContext::input`. Migrating a game (Sky Hop): in a `Game`
  subclass, change the parameter type; in systems, `context.keyboard->WasPressed(k)` becomes
  `context.input->keyboard.WasPressed(k)` (search for `context.keyboard` and `context.keyboard->`); in tests, keep an
  `input::Input input;` instead of an `input::Keyboard keyboard;`, call `input.keyboard.OnKeyDown(...)`, and
  `input.EndUpdate()` after each update. `Keyboard` itself is unchanged.
- **Breaking:** the library target `engine::engine` is now `engine::platform` (the SDL platform), with the SDL-free part split
  out as `engine::core`. Change `target_link_libraries(... engine::engine)` to `engine::platform`.
- `LogSession` no longer installs the SDL log routing itself (it is SDL-free now). Call `core::RouteSdlLog()` after
  making one; `Application` also does. `Log` timestamps now come from `std::chrono`.
- The engine's and the game's error messages go through the log instead of straight to stderr.

## [0.1.0] - 2026-11-18

First release. The engine as of roadmap phases 0 to 9: sparse-set ECS, scheduler with states, event bus,
SDL3 window, input and audio, batched 2D renderer, and debug panel.

### Added

- Engine version in `project(EcsEngine VERSION ...)`, exposed to code as `<core/version.hpp>`
  (`engine::kVersionString` and friends).
- The engine can be consumed from another CMake project with `FetchContent` pinned to a tag;
  the game, tests and benchmarks are not built when the engine is a subproject.
- Release workflow that publishes a GitHub release when a `vX.Y.Z` tag is pushed.

[Unreleased]: https://github.com/brian-md-rose/ecs-engine/compare/v0.26.0...HEAD
[0.26.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.25.0...v0.26.0
[0.25.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.24.0...v0.25.0
[0.24.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.23.0...v0.24.0
[0.23.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.22.1...v0.23.0
[0.22.1]: https://github.com/brian-md-rose/ecs-engine/compare/v0.22.0...v0.22.1
[0.22.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.21.0...v0.22.0
[0.21.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.20.0...v0.21.0
[0.20.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.19.0...v0.20.0
[0.19.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.18.0...v0.19.0
[0.18.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.17.0...v0.18.0
[0.17.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.16.0...v0.17.0
[0.16.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.15.0...v0.16.0
[0.15.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.14.0...v0.15.0
[0.14.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.9.0...v0.14.0
[0.9.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.8.0...v0.9.0
[0.8.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.7.0...v0.8.0
[0.7.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/brian-md-rose/ecs-engine/compare/v0.1.0...v0.3.0
[0.1.0]: https://github.com/brian-md-rose/ecs-engine/releases/tag/v0.1.0
