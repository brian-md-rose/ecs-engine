# Animator

A state graph over the animation clips: states (each a `Clip`), transitions between them, and named parameters the transitions test. Header `graphics/animator.hpp` (Provisional).

```cpp
auto graph = std::make_shared<graphics::AnimatorGraph>();
graph->states = {
    {.name = "idle", .clip = idleClip,
     .transitions = {{.to = 2, .conditions = {{"jump", graphics::AnimatorOp::Trigger}}},
                     {.to = 1, .conditions = {{"speed", graphics::AnimatorOp::Greater, 0.5f}}}}},
    {.name = "run", .clip = runClip,
     .transitions = {{.to = 0, .conditions = {{"speed", graphics::AnimatorOp::Less, 0.5f}}}}},
    {.name = "jump", .clip = jumpClip,   // clip.loop = false
     .transitions = {{.to = 0, .hasExitTime = true, .exitTime = 0.3f}}},
};

registry.Add<graphics::Animation>(hero);
registry.Add<graphics::Sprite>(hero, sprite);
registry.Add<graphics::Animator>(hero, graphics::Animator{.graph = graph});

scheduler.Add(ecs::Phase::LateUpdate, graphics::AnimatorSystem);   // before AnimationSystem
scheduler.Add(ecs::Phase::LateUpdate, graphics::AnimationSystem);

graphics::SetFloat(registry.GetComponent<graphics::Animator>(hero), "speed", 1.0f);
graphics::SetTrigger(registry.GetComponent<graphics::Animator>(hero), "jump");
```

- The graph is shared (`shared_ptr<const AnimatorGraph>`), so many entities can use one.
- A new animator starts in `entry` (default state 0) on its first update.
- Transitions of the current state are tried in order; the first whose conditions all hold is taken. At most one transition happens per update.
- Parameters are floats; bools are 0 or 1; a parameter never set reads 0. `Trigger` conditions are true while the parameter is set, and the transition resets it.
- `hasExitTime` waits until the state has been shown `exitTime` seconds (counted from entering it, not wrapped by a looping clip).
- `AnimatorStateChanged` is published on each change (entering the entry state counts).
- Time is fixed updates, so the time scale slows the animator too.
- Out-of-range state indices are skipped, not crashes.
- The update that puts a new animator in its entry state takes no transition, so the entry state is shown for one update at least.
- Entering a state starts its clip over, also when it is the clip already playing, so a transition from a state to itself restarts the clip.

## Any-state transitions

`AnimatorGraph::anyState` holds transitions that apply from every state, so "hurt" and "die" are written once instead of once per state. They are tried before the current state's own transitions (list the most important first). An any-state transition into the state already shown is skipped unless it has `toSelf = true`; with `toSelf` it restarts that state (a second hit while hurt).

```cpp
graph->anyState = {{.to = 3, .conditions = {{"die", graphics::AnimatorOp::Trigger}}},
                   {.to = 2, .conditions = {{"hit", graphics::AnimatorOp::Trigger}}, .toSelf = true}};
```

## Graphs as data

`graphics/animatorgraphfile.hpp` (Provisional) builds a graph from JSON, so a game writes graphs in files and its code stays small:

```json
{
  "entry": "idle",
  "states": [
    { "name": "idle", "clip": { "sprite": "hero_idle", "secondsPerFrame": 0.15 },
      "transitions": [ { "to": "run", "when": [ { "parameter": "speed", "op": "greater", "value": 0.5 } ] } ] },
    { "name": "run",  "clip": { "firstFrame": { "x": 0, "y": 32, "width": 16, "height": 16 }, "frames": 6 },
      "transitions": [ { "to": "idle", "when": [ { "parameter": "speed", "op": "less", "value": 0.5 } ] } ] },
    { "name": "hurt", "clip": { "sprite": "hero_hurt", "loop": false },
      "transitions": [ { "to": "idle", "exitTime": 0.4 } ] }
  ],
  "anyState": [ { "to": "hurt", "when": [ { "parameter": "hit", "op": "trigger" } ], "toSelf": true } ]
}
```

- A clip is a `sprite` name (looked up through a `ClipResolver`; `SpriteLibrary::ClipOf` fits) or `firstFrame` plus `frames`. `secondsPerFrame` (0.125) and `loop` (true) go with either.
- `to` and `entry` are state names. `when` lists conditions that all must hold. `op` is `greater`, `less`, `equal`, `notEqual` (these take `value`), `true`, `false` or `trigger`. `exitTime` is in seconds. `toSelf` only in `anyState`, and it needs a `trigger` condition (any other condition stays true and would restart the state every update).
- Unknown keys are errors, so a typo doesn't silently do nothing. `ParseAnimatorGraph` / `LoadAnimatorGraph` report every problem with its place (`states[1].transitions[0].to: ...`) and give no graph if there was one. `LoadAnimatorGraph` reads through the `AssetSource`, so graphs can live in a pack.

```cpp
auto& graphs = world.resources.Emplace<graphics::AnimatorGraphs>();
const auto resolve = [&](std::string_view name, float s, bool loop) { return sprites.ClipOf(name, s, loop); };
auto result = graphics::LoadAnimatorGraph("animators/hero.json", resolve);
for (const std::string& error : result.errors) core::LogError(error);
if (result.graph) graphs.Set("hero", result.graph);
```

## In scenes

`Animator` is registered for scenes with one field, `graph`: the name of a graph in the `AnimatorGraphs` resource. While an Animator has no graph, `AnimatorSystem` looks the name up (every update until found, so graphs may be added late). `AnimatorSystem` also adds the `Animation` an Animator needs (once its graph is found, so the Sprite is left alone until then), so a scene entity is just `Transform`, `Sprite` and `Animator`. Set parameters from code (`SetFloat`...); parameters and the current state are runtime and not saved. Resolve sprite clips after the sprite library is built: a clip holds atlas positions, which change when the library is repacked.

Not here yet: an editor panel for drawing the graph, saving a graph back to JSON, blending, layers, and per-transition durations.
