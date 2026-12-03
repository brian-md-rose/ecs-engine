# Dialogue and text boxes

The engine gives a game the parts of an RPG text box: styled text, paging, a typewriter reveal and a choice
menu. They are state and functions, not screens; the game draws the box (a `NinePatch`) and the rows (`Text`
entities) itself. Text is UTF-8 (see [pixel-sheets.md](pixel-sheets.md)).

## Markup

`graphics/textmarkup.hpp`. Tags are in braces:

| Tag | Meaning |
| --- | --- |
| `{c:FF8000}` ... `{/c}` | colour (six hex digits); without `{/c}` it runs to the end |
| `{p:0.5}` | pause that many seconds before the next character is revealed |
| `{pg}` | start a new page here |
| `{{` | a literal `{` |

A `{` that does not start one of these (a typo such as `{c:red}`) stays in the text as written. A
`graphics::Text` with `markup = true` parses its `value` each frame, drawing colours per glyph and dropping the
tags; `visibleBytes` limits how much of the plain text shows (-1 for all). Both are registered, so scenes
can use them.

## Dialogue

`ui/dialogue.hpp`. `ui::Dialogue` splits text into pages of `maxLines` wrapped lines, reveals the current
page at `charsPerSecond` (spaces are free, pauses hold it), and turns pages on `Confirm()`:

```cpp
ui::Dialogue dialogue;
dialogue.Start(font, "Welcome to {c:FF8000}Oakvale{/c}!{p:0.4} Mind the ledge.{pg}Good luck.",
               {.boxWidth = 300, .maxLines = 3, .charsPerSecond = 30});

// each update
dialogue.Update(dt);
if (confirmPressed && dialogue.Confirm()) { /* the last page was closed */ }

auto& text = registry.GetComponent<graphics::Text>(box);
text.value = dialogue.PageSource();          // this page, colours kept
text.markup = true;
text.visibleBytes = static_cast<int>(dialogue.VisibleBytes());
text.wrapWidth = 300;
```

`Confirm()` first shows the rest of the page, then moves to the next page, then finishes (and returns true).
`PageRevealed()` says when to show a "more" arrow or open a `ChoiceMenu`. Wrapping uses the whole page, so
words do not jump between lines as they appear. The `scale` option must match the `Text::scale`.

## Choices

`ui/choicemenu.hpp`. `ui::ChoiceMenu` is a list with a cursor, in one or more columns. `Move` goes through
`PickFocusNeighbour`, the same steering as button focus, and wraps to the far end of the column or row
(`wrap = false` to stop). Disabled choices are skipped. `Confirm()` sets `Chosen()`, `Cancel()` sets
`Cancelled()`. It does not read input: pass it the directions and buttons your game's controls produce
(hold-to-repeat belongs to the input layer).

```cpp
ui::ChoiceMenu menu({"Yes", "No"});
if (down) menu.Move(input::PadDirection::Down);
if (confirm && menu.Confirm()) Answer(*menu.Chosen());
```
