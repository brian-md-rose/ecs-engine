# Lua gameplay scripting

Lua scripting is an optional module. Configure with `-DENGINE_BUILD_SCRIPTING=ON` and link a game or tool to
`engine::scripting` (which brings in `engine::core`). The feature is off by default and does not add Lua or sol2 to
ordinary engine builds. Lua 5.4.8 and sol2 3.5.0 are pinned in `scripting/CMakeLists.txt`.

The module creates one Lua VM on the game thread. It opens the base, coroutine, math, string and table libraries;
filesystem, operating-system and native module loading libraries remain closed. This is intended for trusted project
scripts and is not a security boundary for user mods.

## Setup

Register the script component with the scene type registry, then add scripting before creating scripted entities:

```cpp
auto& types = world.resources.Emplace<engine::ecs::TypeRegistry>();
engine::ecs::RegisterEngineComponents(types);
engine::scripting::RegisterScriptComponents(types);
engine::scripting::AddScripting(world, scheduler);

const auto entity = world.registry.Create();
world.registry.Add<engine::graphics::Transform>(entity);
world.registry.Add<engine::scripting::ScriptComponent>(entity, "assets/scripts/player.lua");
```

Script files are read through `core::Assets()` (the AssetSource), so they load from loose files or a packed archive the same way as every other asset; a path means whatever the current source takes it to mean (relative to the working directory for the default loose-folder source). A script file returns a table of callbacks:

```lua
local Player = { speed = 80 }

function Player:OnCreate()
    Log.Info("player script created")
end

function Player:OnFixedUpdate(dt)
    if Input.IsDown("Right") then
        self.entity:SetPosition(self.entity:X() + self.speed * dt, self.entity:Y())
    end
end

return Player
```

Each entity receives a new instance table whose metatable points at the cached definition table. Mutable instance fields
such as `speed` can be changed independently. The exposed `self.entity` is a generation-checked handle wrapper. It has
`IsValid`, `Destroy`, `HasTransform`, `X`, `Y`, and `SetPosition` (and the component and physics methods below); `Destroy` records a deferred world command. `Input`
provides `IsDown(keyName)` and `WasPressed(keyName)`. `Time.DeltaSeconds()` returns the fixed update duration, and `Log`
provides `Debug`, `Info`, `Warning`, and `Error`.

## Lifecycle and errors

`OnCreate` runs when the component is added, `OnStart` runs before the instance's first update, and
`OnFixedUpdate(dt)` runs in the scheduler's fixed Update phase. `OnDisable` and `OnEnable` run when the component's
`enabled` value changes.
`OnCollision(other)` runs in the same fixed step, after every script has updated, once for each of the two entities in an overlapping pair of `Collider`s (all layers; `other` is an `Entity` handle). It fires on every update while the pair overlaps, not only on the first, and pairs are found by testing every collider against every other, so a game with thousands of colliders should do its heavy collision work in C++ and leave scripts the rare events. A script with no `OnCollision` costs nothing.
`OnDestroy` runs before the component is removed or its entity is destroyed. There is no variable-rate `OnUpdate`: the engine updates at a fixed step, so `OnFixedUpdate(dt)` is the update callback. All callbacks are optional. A callback error
is logged with the script path, entity id and generation, callback name, Lua error and a Lua traceback; that instance is disabled for
further callbacks, except `OnDestroy` cleanup. At shutdown, remaining instances receive `OnDestroy` before the Lua VM is
released.

A script that fails to load (missing file, syntax error, not returning a table) is logged once; entities using it get no callbacks and the file is not read again until the next run.

Script instances are stored in `ScriptManager`, not in the registry's packed component pools. `ScriptComponent` itself
contains only the serializable asset path and enabled flag. It can therefore participate in scene files while Lua tables
and closures remain runtime-only. The manager uses the normal registry add/remove hooks and runs scripts on the main
thread.

## Events, timers, lookup and global scripts

`Events.Subscribe(name, fn)` returns an id; `Events.Publish(name, ...)` calls every handler subscribed at that moment, immediately and in subscription order, passing the extra arguments; `Events.Unsubscribe(id)` removes one. A handler that errors is logged and the rest still run. Subscriptions and timers belong to the script that made them (the entity script running, or the global script) and are removed when that script is destroyed.

`Timer.After(seconds, fn)` and `Timer.Every(seconds, fn)` return an id; `Timer.Cancel(id)` removes one. Time is game time (it advances with the fixed update, so it stops when updates are paused). A repeating timer that falls behind fires once, not once per missed interval, and a timer whose callback errors is cancelled.

`World.Find(name)` returns the first entity whose `Name` matches, or nil.

`ScriptManager::AddGlobalScript(asset)` loads a script that is not attached to an entity (quest rules, game mode). It gets `OnCreate`, `OnStart` and `OnFixedUpdate` like an entity script; `self.entity` is an invalid handle.

## Spawning, components, physics and audio

These bindings are Provisional (`docs/api-stability.md`); they only add to the Lua API, so `kScriptApiVersion` stays at 1.

### Spawning and components

A callback runs inside a loop over the registry, where adding or removing components is not allowed. So a script's structural requests wait in a queue and are applied when the script system finishes its loop (and again after `OnCollision` callbacks). Components added this way are therefore **not there yet** for the rest of the callback, or for `Has`, but are there for every system that runs after the scripts in the same update.

```lua
local bullet = World.Spawn{
    name = "Bullet", x = 40, y = 60,                      -- x, y set Transform.position
    components = {
        Velocity = { x = 120 },
        RigidBody = { gravityScale = 0 },
        Collider = { width = 4, height = 4 },
        Lifetime = { updates = 90 },
        Script   = { asset = "assets/scripts/bullet.lua" },
    },
}
```

- `World.Spawn{name=, x=, y=, components={...}}` creates an entity at once and returns its handle (every field is optional; `World.Spawn()` makes an empty entity). Components are named and filled as in a scene file (`Transform = { position = {x=1, y=2} }`); a field left out keeps its default. `x` and `y` are a shortcut that merges into `Transform`. An entity that is destroyed before the queue is applied is skipped.
- `World.SpawnPrefab(asset, x, y, onSpawn)` loads a scene or prefab JSON file through the AssetSource, as `ecs::LoadScene` would, and puts the first entity (the root) at `x, y` if given (the others keep their saved places or follow it through `Parent`). `onSpawn(root)` is optional and runs once the entities exist. Returns whether the request was queued; a file that fails to load is logged when the queue is applied.
- `entity:Add(name, fields)`, `entity:Remove(name)`, `entity:Has(name)` work with any component registered in the world's `ecs::TypeRegistry`. Adding one the entity has replaces it. A component value is a Lua boolean, number, string or table (a table with keys 1..n is an array); entity references and functions are refused. Mistakes (an unknown component, a field of the wrong type) are logged and the script goes on.
- Both need an `ecs::TypeRegistry` resource in the world (`RegisterEngineComponents`, plus your own types). A `Script` component added this way attaches the script like any other, which gets `OnCreate` when the queue is applied.
- A script spawned by `OnCreate` of another spawned script is held until the next time the queue is applied, so a script that spawns copies of itself grows by a few entities per update, never in one runaway loop.

### Physics

The `Velocity`, `RigidBody`, `BodyContacts`, `Submerged` and `PhysicsWorld` of `collision/physics.hpp` (see [physics.md](physics.md)) are reachable from an entity handle. Units are world units per second.

- `entity:VX()`, `entity:VY()` read the velocity (0 with none). `entity:SetVelocity(x, y)` and `entity:AddVelocity(dx, dy)` (an impulse) change it. If the entity has no `Velocity` it is added when the queue is applied; calls made before then are applied in order (`SetVelocity(5, 0)` then `AddVelocity(1, 0)` gives 6), but `VX()` still reads 0.
- `entity:SetBody{gravityScale=, drag=, bounce=, maxSpeed=, collide=}` sets a `RigidBody`. On an entity that has one, only the fields named change; on one that has none a body is added with the other fields at their defaults. A body is moved by `PhysicsSystem` only with a `Velocity` and (to hit things) a `Collider`.
- `entity:Contacts()` returns `{left=, right=, up=, down=}` from `BodyContacts` (all false with none), `entity:OnGround()` is `Contacts().down`, and `entity:InWater()` and `entity:WaterDepth()` read `Submerged`. Put those components on the entity (`Add("BodyContacts")`) for `PhysicsSystem` to fill them.
- `Physics.Gravity()` returns `x, y` and `Physics.SetGravity(x, y)` changes them (false with no `PhysicsWorld` resource, or a value that is not finite).

### Audio

`Audio` plays through a `scripting::ScriptAudio`, a small interface the game hands the manager, because the scripting module does not link the platform (and so has no sound device of its own). `scripting/devicescriptaudio.hpp` has `DeviceScriptAudio`, which plays through an `audio::AudioDevice`:

```cpp
audio::AudioDevice device;
scripting::DeviceScriptAudio scriptAudio{device};
world.resources.Get<scripting::ScriptManager>().SetAudio(&scriptAudio); // must outlive its use
```

Sounds are read through the AssetSource on first use (so from a pack too), kept, and a file that can't be read is logged once. Music goes to `AudioDevice::PlayMusic` as a file path. Without `SetAudio`, `Audio.IsAvailable()` is false and the other calls do nothing. The `ScriptAudio` must outlive the manager's use of it: the manager's destructor runs `OnDestroy` scripts, which may call `Audio`, so destroy the manager first or call `SetAudio(nullptr)` before the bridge goes.

- `Audio.Play(asset, options)` returns a `Voice` or nil (nothing started: missing file, refused by a limit, no device). Options: `bus` (`"Music"`, `"Sfx"` (default), `"Ui"`, `"Jingle"`, `"Voice"`), `volume`, `pitchVariance`, `priority`, `maxInstances`, `cooldown` (seconds), `loop`, `limitKey`, with the meanings of `audio::PlayOptions`. A bad value falls back to the default, and an unknown bus name refuses the call.
- `voice:Stop(fadeSeconds)`, `voice:Fade(level, seconds)`, `voice:IsPlaying()`.
- `Audio.PlayMusic(asset, fadeSeconds)` (false, logged, on failure), `Audio.StopMusic(fadeSeconds)`, `Audio.IsMusicPlaying()`.
- The mixer groups are the buses: `Audio.SetBusVolume(bus, volume)`, `Audio.BusVolume(bus)`, `Audio.FadeBusVolume(bus, volume, seconds)`, and `Audio.SetMasterVolume(volume)` / `Audio.MasterVolume()`.

## Input, collision events and queries, and Random

Provisional additions; the Lua API only grows, so `kScriptApiVersion` stays at 1.

### Input

`Input` has more than keys. All of it reads the input of the current fixed update, and gives `false`, `0` or an empty string when called outside one.

- Keys: `IsDown(key)`, `WasPressed(key)`, `WasReleased(key)`.
- Pads (every connected pad counts, as `Input::PadDown` does): `PadDown(button)`, `PadPressed(button)`, `PadReleased(button)` with button names `South`, `East`, `West`, `North`, `Start`, `Back`, `L1`, `R1`, `LStick`, `RStick`, `DUp`, `DDown`, `DLeft`, `DRight`; `PadDirectionHeld(dir)` and `PadPushed(dir)` (d-pad or left stick) with `"Up"`, `"Down"`, `"Left"`, `"Right"`; `PadConnected()`.
- Sticks and triggers: `LeftStick()` and `RightStick()` return `x, y` (deadzoned, summed over the pads and kept in the unit circle, y down), `RawRightStick()` is the right stick before the deadzone, `LeftTrigger()` and `RightTrigger()` are 0 to 1.
- Mouse: `MousePosition()` returns `x, y` in screen (logical) pixels, `MouseInside()`, `MouseDown(b)`, `MousePressed(b)`, `MouseReleased(b)` with `"Left"`, `"Right"`, `"Middle"`, and `MouseWheel()`. A world position needs the camera, which the game owns.
- `LastDevice()` is `"Keyboard"`, `"Mouse"` or `"Pad"` (for button icons), and `Typed()` is the text typed this update, as UTF-8.

Named input actions (`input::ActionMap`) are not bound: an action map is typed by each game's own enum, so a game binds the few it wants (see how Tangle Run binds `Game`).

### Collision events and queries

- `OnCollisionEnter(other)` runs the first update a pair of colliders overlaps, `OnCollisionExit(other)` the first update they don't, and `OnCollision(other)` keeps running every update they do. A script that has none of the three costs nothing. Exit also runs when the other entity was destroyed; its handle then reports `IsValid() == false`. A script only gets events from the update it has started: a pair already overlapping when the script starts is reported as entering on its first update.
- `World.OverlapBox(x, y, w, h [, mask])`, `World.OverlapCircle(x, y, r [, mask])` and `World.OverlapPoint(x, y [, mask])` return a list of the entities whose `Collider` overlaps, in entity order. `World.Layer(n)` is the bit for layer n (0 to 31), so a mask is `World.Layer(0) | World.Layer(3)`; the default mask is every layer.
- `World.Raycast(x, y, dx, dy, maxDistance [, mask [, ignore]])` returns `entity, distance, hitX, hitY` for the first collider along the ray, or nil. Colliders are tested as boxes (a circle by its bounding box); a ray that starts inside one hits it at distance 0, so pass your own entity as `ignore` (`World.Raycast(x, y, dx, dy, 100, nil, self.entity)`) to skip the collider you cast from.
- Each query takes a snapshot of the world's colliders, so use them for the occasional question, not for every entity every update. Use `OnCollision` or C++ for broad checks.

### Random

`Random` is the engine's seeded generator, not Lua's `math.random`, so a run is repeatable and its state can be saved. The default seed is 1; `Random.Seed(n)` (or `ScriptManager::SeedRandom(n)`) reseeds it, and `ScriptManager::Rng()` gives C++ the generator to save and restore with the game's other state.

- `Random.Unit()` is a number from 0 up to but not including 1; `Random.Range(a, b)` is a whole number from a to b, both included, in either order; `Random.Chance(p)` is true with probability p.
- `Random.Choice(list)` returns a random element (nil for an empty list), `Random.Shuffle(list)` reorders it in place, and `Random.Weighted(weights)` returns an index from 1 in proportion to the weights (nil for an empty list; a weight of 0 or less is never picked unless all are).

Not included: coroutine waits (`Timer.Wait`), a sandbox for untrusted mods, and writing save files from Lua.

## Camera, screen, particles and animator

These work on resources the game owns, and do nothing (or return `false`) when the resource is missing.

- `Camera.Position()` returns x, y. `Camera.SetPosition(x, y)`, `Camera.Zoom()`, `Camera.SetZoom(n)` (clamped 1 to 64), `Camera.ScreenToWorld(x, y)`, `Camera.WorldToScreen(x, y)`, `Camera.Shake(trauma)` (needs a `graphics::CameraShake` resource) and `Camera.StopShake()`.
- `Screen.FadeOut(seconds)`, `Screen.FadeIn(seconds)`, `Screen.Cover()`, `Screen.Flash(r, g, b, [seconds])`, `Screen.SetFadeColor(r, g, b)`, `Screen.IsCovered()` and `Screen.FadeOpacity()`. Colours are 0 to 255.
- `Lighting.SetEnabled(on)`, `Lighting.IsEnabled()`, `Lighting.SetAmbient(r, g, b)`, `Lighting.Ambient()` and `Lighting.SetLitBelowLayer(n)` change the `graphics::Lighting` resource (see [lighting](lighting.md)). Lights are the `Light` component.
- `Particles.Burst(entity, count)` makes the entity's emitter burst on its next update. `Particles.BurstAt(x, y, count, lookEntity, [owner])` makes particles at a point, copying the look of `lookEntity`'s emitter; it needs the `ecs::ParticleSettings` resource (the particle system creates it on its first run). `Particles.Clear()` removes every particle. `BurstAt` and `Clear` are queued like spawns.
- Animator: `entity:SetFloat(name, v)`, `SetBool(name, v)`, `SetTrigger(name)`, `GetParam(name)` and `AnimState()`. The setters return `false` when the entity has no `Animator`; `GetParam` then returns `0` and `AnimState` returns `""`.

## Hierarchy and component fields

- `entity:Parent()` returns the parent entity, or `nil` when there is none or it was destroyed. `entity:Children()` returns a list of the entities whose `Parent` is this one, in no particular order. It scans every `Parent`, so avoid calling it for many entities every frame.
- `entity:SetParent(other)` is queued. `entity:SetParent(nil)` removes the parent. A change that would make an entity its own ancestor is refused when it is applied, with an error in the log.
- `entity:Get("Sprite")` returns a copy of the component's registered fields as a table (nested tables for structs, lists for arrays), or `nil` if the entity lacks the component or the type is not registered. A component with an entity-valued field cannot be read this way. Changing the copy changes nothing.
- `entity:Set("Sprite", {tint = ...})` is queued and changes only the fields in the table, nested tables included (`{position = {x = 9}}` leaves `y` alone). It adds the component when the entity lacks it. Both need an `ecs::TypeRegistry` resource.

## Save, localization, tween and scene change

- `Save` works on the world's `save::WorldState` resource and does nothing (or returns the fallback) without one. `Save.Flag(key, [fallback])`, `Save.HasFlag(key)` and `Save.SetFlag(key, [value])` (default 1) are named whole numbers. `Save.Value(map, id, key)` (a number or `nil`), `Save.SetValue(map, id, key, value)`, `Save.IsRemoved(map, id)` and `Save.MarkRemoved(map, id)` are per-entity, by the map's name and the entity's `StableId`. Numbers are whole; NaN and huge values are refused. Writing to disk stays with the game.
- `Loc` works on the world's `data::Localization` resource. `Loc.Get(key)` returns the text (the key itself when there is no table), `Loc.Has(key)`, `Loc.Format(key, ...)` fills `{0}` to `{3}` from up to four string or number arguments, `Loc.Language()`, `Loc.SetLanguage(id)` and `Loc.Languages()`.
- `Tween.Position(entity, x, y, seconds, [ease])`, `Tween.Rotation(entity, degrees, seconds, [ease])`, `Tween.Scale(entity, x, y, seconds, [ease])` and `Tween.Value(from, to, seconds, ease, fn)` each start a tween that runs beside the others and moves on every fixed update. An entity destroyed meanwhile ends its tween. `fn(value)` is called every update, the last time with `to`; an error in it is logged and ends the calls. `ease` is a name: `Linear`, `InQuad`, `OutQuad`, `InOutQuad`, `InCubic`, `OutCubic`, `InOutCubic`, `OutBack`, `OutBounce` or `Smooth`. They return `false` for a bad ease, a negative or non-finite time, or an entity without a `Transform`. `Tween.StopAll()` stops them all (from inside a callback too: the tweens not yet updated that step do not run). A duration above a day is refused. Tweens belong to the script manager and are not saved or reloaded.
- `Scene.Load(name)` asks the game to change scene once the scripts' pass is over; if a pass asks more than once, the last request wins. A request made outside a fixed update (a script run from `ExecuteString`) or from an `OnCollision*` callback waits for the next one. Serving a request also stops every running tween. The game owns scene changes, so it supplies the loader with `ScriptManager::SetSceneLoader(fn)`, where `fn(name)` returns whether the scene started. It runs last in the update, so it may rebuild the world or destroy the script manager. Without one, `Scene.Load` returns `false` and logs an error.

## Hot reload, saved state and profiling

`ScriptManager::EnableHotReload(interval)` is for development. Every `interval` seconds of game time it asks the AssetSource whether any loaded script changed (`AssetSource::Stamp`), and reloads one whose stamp has changed and then stayed the same for a second check, so a half-written file is not loaded. `Reload(asset)` does the same on demand. If the new file fails to load or does not return a table, the error is logged and the old version keeps running.

Reloading rebuilds every instance of that script. The sequence for each one is: call `SaveState()` if the script has one, drop the old instance's event subscriptions and timers (`OnDestroy` is **not** called, because it often has gameplay effects), make a new instance from the new file, call `OnCreate`, then `LoadState(saved)` if state was saved. An instance that had already started does not get `OnStart` again; one that had failed starts fresh, so fixing the file and saving is enough to recover. Closures and functions kept from the old file are not updated, which is why the instance is rebuilt instead.

`SaveState()` must return a table of plain data: booleans, numbers, strings and tables of those (keys strings or numbers, nesting at most 16 deep, so no cycles). Functions, entity handles and userdata are refused and logged, and that script's state is dropped. To keep an entity reference, save something that finds it again, such as its `Name`, and look it up with `World.Find` in `LoadState`. `CaptureState(entity)` and `RestoreState(entity, table)` give the same state to C++ so a game can put it in its own save format.

`EnableProfiling(warnSeconds)` times every callback. `Profile()` returns the calls, total and worst time for each script callback, slowest first, and a callback slower than `warnSeconds` is logged once.

## Limits, API version and trust

`ScriptState::SetInstructionBudget(n)` limits each outermost callback (or `ExecuteString`) to about `n` Lua VM instructions. A script that exceeds it gets an "instruction budget exceeded" error, which is handled like any callback error (that instance is disabled, the others keep running). `0` means no limit. The budget is shared by coroutines created after it was set (set it before loading scripts). It does not time native work: a single long call into C++ or a huge string operation is not interrupted.

`SetMemoryLimit(bytes)` caps the Lua VM's heap. Past the limit allocation fails and the script gets an out-of-memory error instead of the process growing without bound. `MemoryUsed()` reports the current use. `0` means no limit.

`kScriptApiVersion` (also `Script.ApiVersion` in Lua) is the version of the script API. A script may declare `ApiVersion = N` in its table; one that asks for a newer version than the engine provides is refused with a logged error. Scripts that declare nothing are accepted.

Scripts are trusted code. The libraries opened are base, coroutine, math, string and table, and `dofile` and `loadfile` are removed, but there is no mod sandbox. Running untrusted mods would still need a separate state per mod, a restricted environment table, and bytecode loading (`string.dump`, binary chunks) disabled.

Packaging: scripts are read only through the AssetSource, so they ship in the `.pak` like any other asset and need no special handling.

## Example: Tangle Run's rules

The sample game keeps its rules in `game/assets/scripts/rules.lua`, a global script. C++ detects what happened (`CollisionSystem` publishes `PelletEaten`, `PowerPelletEaten`, `EnemyEaten`, `PlayerCaught`) and `game/src/luarules.cpp` forwards each event to the script with `ScriptManager::Emit`; the script answers with the `Game` functions bound there (add score, frighten enemies, lose a life, clear the level). The enemies' AI is Lua too (see below). Movement stepping, rendering and sound stay in C++. The point values are read from the `pellet`, `power_pellet` and `fruit` rows of `game/assets/data/pickups.json` (a data table, see [data-tables.md](data-tables.md)) and reach the script as `Game.PelletPoints`, `Game.PowerPelletPoints` and `Game.FruitPoints`; the help screen shows the same values. The enemies' AI is `game/assets/scripts/ai.lua`: for each enemy with somewhere to go, `EnemySteeringSystem` publishes `EnemySteer` with a table describing the enemy (goal, personality, tile, heading, the player, the house) and the script answers with `Game.Turn(direction, col, row)`; `Game.CanEnter`, `Game.Neighbour`, `Game.MazeSize` and `Game.MazeStamp` let it look at the maze. To change what eating a pellet does, edit the script; with hot reload on, the change shows in a running game.

`ScriptManager::Emit(name, args...)` is the C++ way to publish an event to the scripts' `Events.Subscribe` handlers.
