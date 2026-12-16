# devui: Dear ImGui debug tools without the editor

`engine::devui` is the small part of the Dear ImGui support that a game can use on its own: an ImGui context and
overlay host, always-on windows, and a performance widget. The editor ([editor.md](editor.md)) is built on it, but a
game that only wants a debug window does not have to compile the editor's panels, scene code and asset browser.
It is off by default.

## Building it

```
git submodule update --init thirdparty/imgui
cmake -S . -B build/devui -DENGINE_BUILD_DEVUI=ON -DENGINE_BUILD_SCRIPTING=ON
```

That adds the `imgui` target (Dear ImGui with its SDL3 and SDL_Renderer backends), `engine::devui`, the
`tangle_run_devui` executable (Tangle Run with the performance widget) and, with tests on, `devui_tests`.
`ENGINE_BUILD_EDITOR=ON` turns devui on as well, and adds `imgui_demo` (`ImGui::ShowDemoWindow`, used only by the
editor's *ImGui demo* menu item). CI builds devui without the editor on Windows and Linux.

From another project, list `thirdparty/imgui` in `GIT_SUBMODULES` and link `engine::devui` (see
[new-game.md](new-game.md)). Whether a shipping build includes devui is the game's choice; the engine never turns it
on by itself.

## `devui::Overlay`

An `application::EditorHost`: give it to `Application::SetEditorHost`. It owns the ImGui context and backends.

- **F1** shows and hides it. While it is shown, the mouse and keyboard go to its windows when the pointer is over
  one or a text box has focus, and to the game otherwise; `SetGameKeys(true)` sends keys to the game as well.
- **Panels** (`AddPanel(name, draw)`, `SetPanelOpen`, `SetPanelSize`) are floating windows listed in the **Panels**
  menu, drawn while the overlay is shown. `SetMenuBar(bar, dialogs)` adds your own menus.
- **Overlay windows** (`AddOverlayWindow(name, draw, on = true)`, `SetOverlayWindowOn`) are drawn every frame, **even
  while the overlay is hidden**, for a readout that should stay on screen. While hidden they take no input; while the
  overlay is shown they can be moved and closed, and a **Debug** menu switches them on and off.
- `SetLayoutFile(path)` keeps window positions between runs. Docking is an editor feature: devui does not turn it on.

An application has one ImGui context, so it uses either a `devui::Overlay` or an `editor::Editor` as its host,
never both. Give each its own layout file: the editor's holds dock data, which means nothing to devui.

## Performance widget

```cpp
engine::devui::Overlay overlay;
engine::devui::TimedGame timed(game);                 // wraps the Game and times Update and Render
engine::devui::AddPerfWidget(overlay, timed, game.world, &game.scheduler, updateRate);
app.SetEditorHost(&overlay);
app.Run(timed);                                       // run the wrapper, not the game
```

The "Performance widget" overlay window shows the FPS against the update rate, the average and worst frame time, the
update time (summed over the frame's fixed updates) and render time, the entity count, a graph of the last 240 frame
times and the five slowest systems. `TimedGame` keeps timing whether or not the widget is on, but the widget records a frame only while it is drawn, so its history has a gap while it is switched off. Pass a null scheduler for a game without one. `game/devui/main.cpp` is a
complete example.

`devui/profiler.hpp` holds the plain data behind it (`ProfilerHistory`, `Summarize`, `SlowestFirst`,
`CountsByPopulation`); the editor's Profiler panel uses the same types.

## Moving a game between the editor and devui

A game that links the editor today needs no change. To use devui in a development build instead, change
`ENGINE_BUILD_EDITOR` to `ENGINE_BUILD_DEVUI`, link `engine::devui` instead of `engine::editor`, and use a
`devui::Overlay` as the host.
