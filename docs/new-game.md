# Starting a new game on the engine

A game lives in its own repository and takes the engine as a tagged release. This page is the whole
path from an empty folder to a window with the editor around it. It was checked by building a
throwaway project outside this repository against the engine's `main` after v0.9.0, with
`ENGINE_BUILD_EDITOR` on. The flow is the same for a release tag, and
`v0.14.0` is the first tag that includes this page and the missing-imgui message.

## Layout

```
my-game/
  CMakeLists.txt
  src/main.cpp
  assets/scenes/        scenes the editor opens and saves (committed)
```

## CMakeLists.txt

```cmake
cmake_minimum_required(VERSION 3.25)
project(MyGame LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(ecs_engine
    GIT_REPOSITORY https://github.com/brian-md-rose/ecs-engine.git
    GIT_TAG        v0.18.0                             # pin a release, never a branch
    GIT_SUBMODULES thirdparty/SDL thirdparty/imgui     # imgui only matters when the editor or devui is on
    GIT_SHALLOW    TRUE)
set(ENGINE_BUILD_EDITOR ON)                            # optional; leave it out for a shipping-only build
# set(ENGINE_BUILD_DEVUI ON)                           # or just the ImGui overlay and performance widget, no editor (docs/devui.md)
FetchContent_MakeAvailable(ecs_engine)

add_executable(my_game src/main.cpp)
target_link_libraries(my_game PRIVATE engine::editor SDL3::SDL3)   # engine::devui for devui only; engine::platform for neither
```

Notes:

- `GIT_SUBMODULES` must name both `thirdparty/SDL` and (for the editor) `thirdparty/imgui`.
  Without imgui, configuring stops with a message saying so.
- `engine::editor` links `engine::platform`, which links `engine::core`. `SDL3::SDL3` is linked
  directly only so `main.cpp` can include `<SDL3/SDL_main.h>`.
- The engine's strict warning flags (`engine::warnings`) apply to the engine's targets only. Link
  `engine::warnings` yourself if you want the same flags on your code.
- The editor is Windows-first. It builds on Linux and macOS too, but only Windows is checked.

## main.cpp

A game is a `ScheduledGame`: a world plus systems. The standalone editor makes copies of it (one
to edit, one per Play), so give it a constructor that fills the world and registers systems, and
never let it write to disk.

```cpp
#include <SDL3/SDL_main.h>
#include <memory>
#include "application/application.hpp"
#include "application/scheduledgame.hpp"
#include "editor/editor.hpp"
#include "editor/editorgame.hpp"

namespace
{
	class MyGame final : public engine::application::ScheduledGame
	{
	public:
		MyGame()
		{
			// world.resources.Emplace<...>(); scheduler.Add(engine::ecs::Phase::Update, ...);
		}
	};
}

int main(int, char**)
{
	engine::application::Application app({});   // a window config goes here
	engine::editor::Editor editor;
	engine::editor::EditorGame game(editor, {.makeGame = [] { return std::make_unique<MyGame>(); },
	                                         .sceneFolder = "assets/scenes"});
	editor.SetVisible(true);
	app.SetEditorHost(&editor);
	return app.Run(game);
}
```

To ship without the editor, run `MyGame` directly with `app.Run(game)` and link `engine::platform`.

## Your own components

Register each component with the type registry (see [scenes](scenes.md)) so scenes, prefabs, the
Inspector and undo see it. `EditorGameConfig` is where a game adds Inspector widgets, menu
commands, an asset folder, a grid painter and Play hooks; `game/editor/main.cpp` is the reference
registration block. Keep the scene and asset folders in your repository's source tree (not next to
the executable) so edits are committed, as Tangle Run does with a compile definition.

## Updating the engine

Change `GIT_TAG` to the next release and read its [changelog](../CHANGELOG.md) entry. Minor
releases before 1.0 may break the API. See [releasing](releasing.md) for how tags are made.
