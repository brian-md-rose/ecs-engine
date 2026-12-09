# Building

Needs **CMake 3.25+** and a **C++20** compiler. Windows with Visual Studio is the primary platform; CI also builds GCC and Clang on Linux.

## Get the code

SDL3 is a git submodule:

```bash
git clone --recurse-submodules https://github.com/brian-md-rose/ecs-engine.git
# or, in an existing clone:
git submodule update --init
```

## Windows (Visual Studio)

```bash
cmake --preset msvc
cmake --build --preset debug
ctest --preset debug
```

Open `build/msvc/EcsEngine.slnx` to debug; `game` is the startup project. The game is `build/msvc/game/<Config>/game.exe`; tests are `engine_core_tests.exe`, `engine_tests.exe` and `game_tests.exe` in `build/msvc/tests/<Config>/`.

## Linux / macOS (Ninja)

```bash
cmake --preset ninja-clang      # or ninja-gcc, ninja-asan
cmake --build --preset ninja-clang
ctest --preset ninja-clang
```

## Options

| Option | Effect |
|---|---|
| `-DENGINE_BUILD_TESTS=OFF` | skip tests (Catch2 is fetched only when tests or benchmarks are on) |
| `-DENGINE_BUILD_BENCHMARKS=OFF` | skip benchmarks |
| `-DENGINE_BUILD_GAME=OFF` | engine only |
| `-DENGINE_BUILD_DEVUI=ON` | build the ImGui overlay host and performance widget without the editor (`engine::devui`, `tangle_run_devui`); same submodule |
| `-DENGINE_BUILD_EDITOR=ON` | build the editor and `tangle_run_editor`; run `git submodule update --init thirdparty/imgui` first |

## Benchmarks

`engine_benchmarks` times `Registry::Each` and add/remove churn at 1k, 10k and 100k entities. Use an optimized build: `cmake --build --preset bench` on Windows, or the `ninja-bench` preset elsewhere. They are not run by `ctest`.

## Warnings and style

All targets treat warnings as errors. Code style is in [STYLE.md](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/STYLE.md); format with clang-format. Files use LF line endings.
