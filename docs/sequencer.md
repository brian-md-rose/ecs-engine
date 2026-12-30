# Sequencer and tweens

`sequence/sequencer.hpp` (`engine::sequence`) is a queue of timed steps run one after another. It is for anything
that reads as "do this, wait, then that": a battle's message flow, a cutscene, a screen effect. Written as a
sequence it stays top to bottom, instead of a state machine with a timer per state.

```cpp
sequence::Sequencer sequencer;
sequencer.Call([&] { dialogue.Start(font, "A wild {c:FF8000}Embat{/c} appeared!", options); })
    .WaitUntil([&] { return dialogue.Finished(); })          // the player pressed confirm through the pages
    .Tween(1.0f, 0.0f, 0.4f, sequence::Ease::OutQuad, [&](float a) { enemy.alpha = a; })
    .Wait(0.2f)
    .Call([&] { PlayHit(); });                                // a sound is just a call
```

## Steps

| Step | Does |
| --- | --- |
| `Wait(seconds)` | takes that long |
| `WaitUntil(condition)` | holds until the condition returns true; asked once per update, so one that is already true takes no time |
| `Call(action)` | runs the function (play a sound, start a dialogue, change state, append more steps) |
| `Tween(from, to, seconds, ease, setter)` | calls `setter(value)` every update; `setter(from)` at the start and exactly `setter(to)` at the end |
| `Together(a, b, ...)` | runs several `Sequencer`s side by side and ends when the last one is empty |

Time carries over from step to step, so two one-second steps take two seconds whatever the update size, and a step
that takes no time (a `Call`, a tween of 0 seconds) runs in the same update as the step before it.

## Running it

A sequencer is plain state, so a game can own as many as it likes. Drive one yourself with `Update(dt)` (it returns
the time left over once the sequence has ended), or emplace one as a resource and let the system do it:

```cpp
world.resources.Emplace<sequence::Sequencer>();
scheduler.Add(ecs::Phase::Update, "Sequencer", sequence::SequencerSystem);
```

Add a run condition if it should stop while paused.

- `Skip()` finishes everything now: calls run, tweens jump to their end value, waits end and `WaitUntil`
  conditions are not asked. Use it for a "skip cutscene" button.
- `Clear()` forgets the steps without running them; tweens stay wherever they got to.
- A `Call` may append steps (they run after the ones already queued), or `Clear()` or `Skip()` the sequencer it
  is in; that takes effect once the call returns.
- A run of steps that take no time is cut off after 10 000 in one update, with a warning, in case a call keeps
  appending itself.
- A step is a `std::function`, so what it captures must outlive the sequence. A sequencer is movable, not copyable.

## Easing

`Ease`: `Linear`, `InQuad`, `OutQuad`, `InOutQuad`, `InCubic`, `OutCubic`, `InOutCubic`, `OutBack` (overshoots a
little before settling), `OutBounce` and `Smooth` (smoothstep, `3t^2 - 2t^3`). `ApplyEase(ease, t)` and `EaseBetween(from, to, t, ease)` are plain
functions, handy outside a sequence too. Every ease is exactly 0 at the start and exactly 1 at the end.

## Moving entities

`sequence/tweens.hpp` has `TweenPosition`, `TweenRotation` and `TweenScale`, which move an entity's `Transform`.
They start from where the entity is when the step begins, not when it was queued, and do nothing if the entity is
gone by then, so a cutscene outlives the thing it moves. They keep the registry by reference: use the
sequencer of the same `World`.

```cpp
sequence::TweenPosition(sequencer, world.registry, door, {120, 64}, 0.5f, sequence::Ease::OutQuad);
```

## Text, fades and maps

Text steps use [dialogue.md](dialogue.md): start a `Dialogue` in a `Call`, then `WaitUntil` it is `Finished()`
(the game's input system calls `Confirm()`). A screen fade is a tween of `ScreenFade` or a `MapTransition`
(see [maps.md](maps.md)) followed by a `WaitUntil` it is no longer busy.
