---
name: imgui-ui-ux
description: Design, change or review Dear ImGui code in ecs-engine (editor panels, devui overlay windows, debug widgets). Use when touching ImGui:: calls, editor/ or devui/ code, or when asked about editor UX, docking, keyboard focus or input capture.
---

# Dear ImGui panels in ecs-engine

Adapted from [imgui-ui-ux-engineering](https://github.com/muhosekerci/imgui-ui-ux-engineering) by muhosekerci
(MIT, notice in `LICENSE` next to this file), trimmed to the rules that apply to this repo. The engine-specific part
is `references/our-editor.md`: read it before editing `editor/` or `devui/`. The general review checklist and
component contracts are in `references/design-playbook.md`; read it for a new panel or a review.

Dear ImGui is built for tools like this editor and the devui overlay. It has weak built-in accessibility and no
right-to-left or complex text shaping; say so rather than implying a theme change fixes it.

## Approach

Treat a request as one of: a new panel, a change to an existing one, a component, or a code review. A review is not
a cosmetic reskin: look at hierarchy, interaction cost, error recovery, density and technical correctness together.

1. **Know the user and the task.** Who uses the panel, what are the top three jobs, how many items can it show
   (10 or 10,000), which actions are destructive?
2. **Put the primary action near its object.** Contextual actions go beside the selection or in the inspector; rare
   settings go in a menu or a collapsing header. Never make colour the only carrier of meaning.
3. **Design the states.** Every view needs empty, no-result, loading, error, disabled and destructive-confirmation
   behaviour (see the state matrix in the playbook), not only the happy path.
4. **Check the keyboard.** Tab order, Escape to cancel, Enter to confirm, visible focus, and which keys the game
   still receives.
5. **Audit the code** with the rules below.
6. **Test the edges.** Narrow and wide panel, long names, no data, hundreds of rows, a failed operation, keyboard
   only.

## Implementation rules

**State and identity**
- The application model is the single source of truth. Keep only presentation state in the UI (open flag, filter
  text, drag preview).
- IDs must be unique within a window. In loops and dynamic lists use `PushID` with a stable key (entity id, name),
  not a loop index that shifts when rows move. `##suffix` hides label text from the ID; `###id` keeps the ID stable
  while the visible label changes. Two identical labels in one scope silently share state.
- Every `Push*` needs its `Pop*` and every `Begin*` its `End*` on every path. `Begin` and `BeginChild` need their `End` even when they return false; `BeginPopup`, `BeginMenu`, `BeginTable` and the like call `End*` only when they returned true.
- Pointer-backed text from the model must be non-null before it reaches `Selectable` or `TextUnformatted`.

**Layout and large data**
- Use `BeginTable`, available width and spacing, not fixed pixel coordinates. Test the narrowest panel.
- For long lists build a filtered, stable-ID index and draw it with `ImGuiListClipper`. A column flagged `Sortable`
  must actually sort via `ImGuiTableSortSpecs`. Show sort direction, an active-filter summary and a real empty result.
- No heap allocation per row per frame; cache strings the model owns.

**Input**
- Always forward raw events to ImGui. Use `io.WantCaptureMouse`, `io.WantCaptureKeyboard` and `io.WantTextInput` to
  decide whether the game also gets the event. Never route a game shortcut while a text box has focus.
- Request keyboard focus only on an explicit action (a panel opens, a row is selected from code), never every frame.
- Escape cancels, Enter confirms, a drag that previews live commits one undo entry when it ends.

**Visuals**
- Aim for 4.5:1 contrast on normal text, 3:1 on large text. Separate layers with `WindowBg`/`ChildBg`/`PopupBg`
  and borders. Use disabled controls with a short reason (`BeginDisabled` plus a tooltip), not silently missing ones.
- Modals are for a short decision whose title names the verb and the target. Toasts are for brief success and undo;
  a data-loss or safety failure also needs a persistent place (the Console or Issues panel).
- Prefer built-in widgets, tables and popups over draw-list code. A custom control needs one ID, one hit area,
  written click/drag/cancel behaviour, clipping, and every state drawn.

**Version and DPI**
- The pinned Dear ImGui is v1.92.9b-docking (`thirdparty/imgui`). Check a newer API against that tree, not from
  memory. In 1.92 fonts scale dynamically; if the DPI scale is ever added, make exactly one owner of the font scale
  and call `ScaleAllSizes` only on a freshly reset style.

## Review output

For a review give findings as **Critical / High / Medium / Low**, each with `file:line`, evidence, impact, a fix and
how to check it. Do not rewrite panels that were not asked about.

## Quick release gate

- Obvious primary action; selected, hover, focus, disabled, error and empty states distinguishable.
- Unique IDs, balanced Push/Pop and Begin/End.
- Escape, Enter, shortcuts and input capture behave.
- Large lists clip, sort and filter; null model text is safe.
- Narrow panel, long text and keyboard-only use were tried.
- A new panel is registered, given a dock area, and does not change the name of an existing one.
