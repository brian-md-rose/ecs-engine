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
`IsValid`, `Destroy`, `HasTransform`, `X`, `Y`, and `SetPosition`; `Destroy` records a deferred world command. `Input`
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

Not included: spawning entities from scripts (the engine's command buffer can add and destroy but not create, so it needs its own design), and physics, audio and animation bindings, which wait for a game that needs them.

The module deliberately does not provide hot reload, state persistence, mod isolation,
or instruction and memory budgets. Add those only with a defined game need and policy.
