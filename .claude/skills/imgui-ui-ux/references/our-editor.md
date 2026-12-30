# ImGui in ecs-engine: panels, docking and the overlay

Facts checked against the code (`editor/`, `devui/`, `docs/devui.md`, `docs/editor.md`). Re-check a line before
relying on it if the file has changed.

## Layers

- `engine::devui` (`devui/`) is the ImGui context, backends and `devui::Overlay`. It is an
  `application::EditorHost`. `engine::editor` (`editor/`) wraps an `Overlay` inside `editor::Editor`, adds docking
  and the editor panels. An application has **one** ImGui context, so one host: an `Overlay` or an `Editor`, never both.
- Dear ImGui is the submodule `thirdparty/imgui`, pinned to v1.92.9b-docking. Docking is on only in the editor
  (`ImGuiConfigFlags_DockingEnable` in the hook set by `Editor`); devui does not turn it on.
- `Overlay` turns on `ImGuiConfigFlags_NavEnableKeyboard`. F1 shows and hides the whole overlay.

## Panels

- `Overlay::AddPanel(name, draw)` / `Editor::AddPanel` registers a floating window listed under **Panels**. A panel's
  `name` is its ImGui window title, which is its window ID: the saved layout and dock data are keyed by it.
  **Renaming a panel loses its saved position and dock slot**, and `Editor::SetPanelDock` looks panels up by that name.
  Use `###` if a title must change while the ID stays.
- Which panels are open is saved in the layout `.ini` through a custom `[devui][Panels]` settings handler
  (`Overlay::RegisterPanelSettings`). A new panel therefore starts closed or open per its default, then follows the file.
- A panel may add more panels while it draws. Register in the module's registration block, not inside `draw`
  unless it truly depends on runtime data.
- Give a new editor panel a dock area with `Editor::SetPanelDock(name, DockArea::...)`: Left (hierarchy), Right
  (inspector, scene), Bottom (assets, console, issues), Center (viewport, game). It returns false if the panel is not
  registered yet, so register first.
- `SetPanelSize` is only the first-open size; a saved layout wins.

## Docking

- `Editor::DrawDockSpace` calls `ImGui::DockSpaceOverViewport` with `ImGuiDockNodeFlags_PassthruCentralNode`, so the
  middle stays see-through and the game shows through. Do not give the dock space a background or a panel that fills
  the centre unless it is meant to hide the game (the Viewport panel does).
- The default arrangement is built by `Editor::BuildDefaultLayout` with `DockBuilder*` (left 20 %, right 28 %,
  bottom 28 %). It runs when the layout file has no dock data or when **Panels > Reset layout** is picked. Do not
  call `DockBuilder` every frame: it throws away what the user arranged.
- `io.ConfigDockingWithShift` is false: panels dock by dragging the title without Shift. Keep it consistent.
- Give the editor and a devui host different layout files. The editor's holds dock data that means nothing to devui.

## Input capture (overlay)

`Overlay::OnEvent` is the model to follow:
- ImGui gets every event while the overlay is shown. A mouse event goes to the game only when
  `io.WantCaptureMouse` is false; a key goes to the game only when `io.WantCaptureKeyboard` is false.
- **Key and button releases always also reach the game**, so something it saw go down is never left held.
- `SetGameKeys(true)` (the standalone editor sets it while a game is played and the Viewport has the pointer or focus)
  sends keys to the game too, except while `io.WantTextInput` is true, so typing in a text box never moves the player.
  It also turns keyboard navigation off, which otherwise takes the arrow keys.
- Quit, window and controller events always reach the game.
- Editor shortcuts check `io.WantTextInput` first (see `editorgame.cpp`) so they do not fire while typing.

## Overlay windows (always-on readouts)

`Overlay::AddOverlayWindow(name, draw, on)` windows draw **every frame, even while the overlay is hidden**, and take
no input then. While the overlay is shown they can be moved and closed, and a **Debug** menu switches them on and
off. Use them for a readout like the performance widget (`devui::AddPerfWidget`), not for something that needs a click.
The overlay draws in real window pixels, not the game's logical size, so text stays sharp; do not scale ImGui
coordinates by the game's logical resolution.

## IDs already in use here

Loops use `PushID` with a stable key: entity id (`entitypanels.cpp`, `consolepanel.cpp` uses the record id), a name
string (`buildsettings.cpp`, `entitypanels.cpp` field and component names) or the row index where rows do not
reorder. Follow that: prefer a key that survives reordering, and check any new `PushID(int)` index loop for rows that
can be sorted, filtered or deleted.

## Adding a panel: checklist

1. Draw function with every state: empty, no result, error (also logged to the Console), disabled with a reason.
2. Register it with a stable name and `SetPanelDock`.
3. Open/close and layout persistence need nothing extra; confirm it appears under **Panels** and survives a restart.
4. Text boxes and shortcuts respect `io.WantTextInput`.
5. Docs: add it to the panel list in `docs/editor.md`, and a `changelog.d/<slug>.added.md` fragment.
6. Windows check by Brian: the layout looks right with Reset layout and with a saved layout.
