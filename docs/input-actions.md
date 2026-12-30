# Input actions and rebinding

`input/actions.hpp` (`engine::input::ActionMap`) maps what the player means (Confirm, MoveUp, Pause) to the keys,
pad buttons and stick or d-pad directions that mean it. A game asks about actions and never about keys, so the
player can rebind, and a pad works the same as the keyboard.

```cpp
enum class Action { MoveUp, MoveDown, Confirm, Count };

input::ActionMap actions;
actions.Define("MoveUp");  actions.Define("MoveDown");  actions.Define("Confirm");   // ids 0, 1, 2: the enum's order
actions.Bind(0, input::Key::Up);   actions.Bind(0, input::Key::W);   actions.Bind(0, input::PadDirection::Up);
actions.Bind(1, input::Key::Down); actions.Bind(1, input::Key::S);   actions.Bind(1, input::PadDirection::Down);
actions.Bind(2, input::Key::Enter); actions.Bind(2, input::PadButton::South);

// once at the start of each game update (a resource and a system in the Input phase):
actions.Update(*context.input, context.dt);

if (actions.Pressed(2)) Accept();
if (actions.Repeated(1)) cursor.Down();       // a menu
```

- **Several inputs per action, several actions per input.** `Bind` adds; `Unbind`, `ClearBindings` and
  `UnbindEverywhere` remove. `ActionsUsing(key)` lists the actions a key is on, so a rebinding screen can warn
  about a clash (or move the key, as `game::Controls` does: one action per key).
- **Pad directions** are the d-pad or the left stick, whichever (`Input::PadDirectionHeld`). Pad buttons are
  by position (`South` and so on). `Update(keyboard)` with no `Input` ignores pads.
- **Held, Pressed, Released.** `Pressed` is a change from not held to held since the last update, and a tap that
  went down and up between two updates still counts. A second key for an action that is already held is not a
  press, but `HadPress` is true for it (a game that buffers the last direction wants that).
- **Repeating** for menus: `Repeated` is true on the press, again after `repeatDelay` (0.4 s) held, then every
  `repeatInterval` (0.1 s). A long update fires once, not a burst. An interval of 0 turns it off. Pass the
  update's seconds to `Update`.
- Bindings can change at any time, even with keys held: the state is worked out from the devices on the next
  `Update`.

## Saving bindings

```cpp
actions.Save(folder / "bindings.json");     // ToJson to a file
actions.Load(folder / "bindings.json");     // false if missing or unreadable; nothing changes then
```

The file is by action name, with key and button names from `input/names.hpp` (`KeyName`, `FindKey`,
`PadButtonName`, `FindPadButton`, `PadDirectionName`, `FindPadDirection`):

```json
{ "version": 1, "actions": { "Confirm": { "keys": ["Enter", "Space"], "padButtons": ["South"], "padDirections": [] } } }
```

For a rebinding screen, `KeyLabel(key)` gives the text to show a player ("SPACE", "PAGE UP", "ESC", "1"), upper case
like `PadButtonLabel(family, button)` does for pad buttons. It is for display only: save `KeyName`. `FindKeyByLabel` reads a label
back in any case.

Loading sets the bindings of each defined action the file lists (for each of `keys`, `padButtons` and
`padDirections` it gives; one it leaves out is kept). Actions the game has since dropped are ignored, a name the
engine does not know is skipped with a warning, and an action the file does not list keeps its defaults, so a
game that adds an action later keeps its players' other bindings. A file in the wrong shape changes nothing.

Tangle Run's `game::Controls` is built on this (`Controls::Bindings()` gives the map).

## Text fields

`input::TextField` (`input/textfield.hpp`, Provisional) edits one line of text without drawing it: `text`, a `maxBytes` limit, and `Update(input)` once per game update. It appends `input.typed` (control characters and invalid UTF-8 are dropped, and a character that would not fit under the limit is skipped, never cut in half) and erases one whole character for each Backspace press, repeating after `repeatDelay` updates every `repeatInterval` updates while the key stays held. `Update` returns true when the text changed; `Type` and `EraseLast` are there for a game that reads keys itself.
