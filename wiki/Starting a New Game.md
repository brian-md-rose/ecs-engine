# Starting a new game

A game lives in its own repository and takes the engine as a tagged release. Full walk-through: [docs/new-game.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/new-game.md).

```cmake
include(FetchContent)
FetchContent_Declare(ecs_engine
    GIT_REPOSITORY https://github.com/brian-md-rose/ecs-engine.git
    GIT_TAG        v0.10.0
    GIT_SUBMODULES thirdparty/SDL   # add thirdparty/imgui for the editor
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(ecs_engine)

target_link_libraries(my_game PRIVATE engine::platform)   # engine::core for headless tools
```

- As a subproject the engine builds only the library (tests, benchmarks and game default to OFF).
- Log `engine::kVersionString` to record which engine you built against.
- On Windows you can hide the console window; see [releasing.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/releasing.md).
- Related guides: [UI](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/ui.md), [display](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/display.md), [gamepads](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/gamepad.md), [audio](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/audio.md).
