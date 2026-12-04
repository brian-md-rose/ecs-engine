# State stack

States (`ecs/states.hpp`) can be pushed and popped, so a menu, a dialogue or a battle can sit over a screen that
stays alive underneath, paused but still drawn, and comes back as it was. `Set` still replaces the top value, so
a game that does not push behaves as before.

```cpp
enum class Mode { Overworld, Menu, Dialogue, Battle };

scheduler.AddState(world, Mode::Overworld);
scheduler.AddOnPause(Mode::Overworld, "FreezeNpcs", FreezeNpcs);    // optional: pushed over
scheduler.AddOnResume(Mode::Overworld, "ThawNpcs", ThawNpcs);       // optional: top again after a pop
scheduler.Add(Phase::Update, "Walk", Walk, InState<Mode::Overworld>);               // only while on top
scheduler.Add(Phase::Render, "Overworld", DrawWorld, InStateOrBeneath<Mode::Overworld>); // on top or covered

world.resources.Get<NextState<Mode>>().Push(Mode::Menu);   // from a system
world.resources.Get<NextState<Mode>>().Pop();              // back to the overworld
```

- `Push(v)`: runs the covered value's pause systems, then `v`'s enter systems. The covered value is not exited,
  so its `DespawnOnExit` entities stay and its enter systems do not run again.
- `Pop()`: runs the top value's exit systems (and removes its `DespawnOnExit` entities), then the resumed value's
  resume systems. Nothing beneath: ignored.
- `Set(v)`: replaces only the top value; what is beneath is untouched.
- The last request of any kind in an update wins, and all take effect at the start of the next update, like `Set`.
- `InState<...>` is true only for the value on top, so a covered screen's systems stop. Use `InStateOrBeneath<...>`
  for ones that should keep going, usually drawing. `State<T>::Depth()` and `IsOrBeneath(v)` answer the same
  questions in code.
- Sub-states are not paused by a push: guard their systems with these conditions if they must stop.
- `DespawnOnExit<T>{v}` is matched by value, so with the same value stacked twice, popping the top one also removes
  the entities scoped to the one beneath it. Stack different values, or scope such entities with your own component.
- Code that reads `NextState::requested` sees only `Set` requests; use `Pending()` to ask whether any change (`Set`,
  `Push` or `Pop`) is waiting. `Clear()` drops all kinds.
