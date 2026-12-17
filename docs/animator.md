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

Runtime only: `Animator` is not saved in scenes (neither is `Animation`), so a game builds its graphs in code.

Not here yet: an editor panel for drawing the graph, loading graphs from files, blending, layers, and per-transition durations.
