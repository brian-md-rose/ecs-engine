# Lua gameplay scripting

Lua scripting is an optional module. Configure with `-DENGINE_BUILD_SCRIPTING=ON` and link a game or tool to
`engine::scripting` (which brings in `engine::core`). The feature is off by default and does not add Lua or sol2 to
ordinary engine builds. Lua 5.4.8 and sol2 3.3.1 are pinned in `scripting/CMakeLists.txt`.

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

Script asset paths are interpreted relative to the process working directory. Package or resolve paths against a game
asset root when integrating the module into a game. A script file returns a table of callbacks:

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
`OnDestroy` runs before the component is removed or its entity is destroyed. All callbacks are optional. A callback error
is logged with the script path, entity id and generation, callback name, and Lua error; that instance is disabled for
further callbacks, except `OnDestroy` cleanup. At shutdown, remaining instances receive `OnDestroy` before the Lua VM is
released.

Script instances are stored in `ScriptManager`, not in the registry's packed component pools. `ScriptComponent` itself
contains only the serializable asset path and enabled flag. It can therefore participate in scene files while Lua tables
and closures remain runtime-only. The manager uses the normal registry add/remove hooks and runs scripts on the main
thread.

The initial module deliberately does not provide hot reload, state persistence, event subscriptions, timers, mod isolation,
or instruction and memory budgets. Add those only with a defined game need and policy.
