# Catch2 is fetched by the top-level CMakeLists.txt (the benchmarks use it too).

# Every test file, picked up automatically (CONFIGURE_DEPENDS re-globs on each build).
# Files under game/ test the game and go in game_tests. Of the rest, the ones that need the SDL
# platform library (listed below) go in engine_tests; everything else tests engine::core and goes
# in engine_core_tests, which links no SDL at all. That keeps engine::core honest: a test that
# needs SDL fails to link there.
file(GLOB_RECURSE TEST_HEADERS CONFIGURE_DEPENDS *.hpp)
file(GLOB_RECURSE ENGINE_TEST_SOURCES CONFIGURE_DEPENDS *_tests.cpp)
file(GLOB_RECURSE GAME_TEST_SOURCES CONFIGURE_DEPENDS game/*_tests.cpp)
list(REMOVE_ITEM ENGINE_TEST_SOURCES ${GAME_TEST_SOURCES})
file(GLOB_RECURSE EDITOR_TEST_SOURCES CONFIGURE_DEPENDS editor/*_tests.cpp)
list(REMOVE_ITEM ENGINE_TEST_SOURCES ${EDITOR_TEST_SOURCES})
file(GLOB_RECURSE DEVUI_TEST_SOURCES CONFIGURE_DEPENDS devui/*_tests.cpp)
list(REMOVE_ITEM ENGINE_TEST_SOURCES ${DEVUI_TEST_SOURCES})
file(GLOB_RECURSE SCRIPTING_TEST_SOURCES CONFIGURE_DEPENDS scripting/*_tests.cpp)
list(REMOVE_ITEM ENGINE_TEST_SOURCES ${SCRIPTING_TEST_SOURCES})

# Tests of the platform library (paths: SDL_GetBasePath; debug panel: the renderer; sheet
# manifests: image files).
set(PLATFORM_TEST_NAMES
    application/screenshot_tests.cpp
    application/timelink_tests.cpp
    audio/audiodevice_tests.cpp
    audio/soundfile_tests.cpp
    content/sheetcheck_tests.cpp
    collision/colliders_tests.cpp
    collision/grid_tests.cpp
    collision/pairs_tests.cpp
    collision/shapes_tests.cpp
    collision/tileshapes_tests.cpp
    collision/mover_tests.cpp
    core/paths_tests.cpp
    core/timecontrol_tests.cpp
    debug/debugpanel_tests.cpp
    graphics/sheetmanifest_tests.cpp
    graphics/spritelibraryfile_tests.cpp
    graphics/window_tests.cpp)
set(PLATFORM_TEST_SOURCES ${PLATFORM_TEST_NAMES})
list(TRANSFORM PLATFORM_TEST_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
set(CORE_TEST_SOURCES ${ENGINE_TEST_SOURCES})
list(REMOVE_ITEM CORE_TEST_SOURCES ${PLATFORM_TEST_SOURCES})

add_executable(engine_core_tests ${CORE_TEST_SOURCES} ${TEST_HEADERS})
target_link_libraries(engine_core_tests PRIVATE engine::core engine::warnings Catch2::Catch2WithMain)
target_include_directories(engine_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(engine_tests ${PLATFORM_TEST_SOURCES} ${TEST_HEADERS})
target_link_libraries(engine_tests PRIVATE engine::platform engine::warnings Catch2::Catch2WithMain)
target_include_directories(engine_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(MSVC)
    # C4868 (brace-init evaluation order) fires inside Catch2's assertion
    # templates, which are instantiated in our test files; not our code.
    target_compile_options(engine_core_tests PRIVATE /wd4868)
    target_compile_options(engine_tests PRIVATE /wd4868)
endif()
# The sound file tests read small files from tests/data.
target_compile_definitions(engine_tests PRIVATE ENGINE_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
# Mirror the folder layout as IDE filters: core/, ecs/, graphics/, input/.
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${ENGINE_TEST_SOURCES} ${TEST_HEADERS})

include(Catch)
catch_discover_tests(engine_core_tests)
catch_discover_tests(engine_tests)

# The devui overlay's smoke tests, only when devui is built (ENGINE_BUILD_DEVUI, or the editor, which needs it).
if(TARGET engine_devui)
    add_executable(devui_tests ${DEVUI_TEST_SOURCES})
    target_link_libraries(devui_tests PRIVATE engine::devui engine::warnings SDL3::SDL3 Catch2::Catch2WithMain)
    if(MSVC)
        target_compile_options(devui_tests PRIVATE /wd4868)
    endif()
    catch_discover_tests(devui_tests)
endif()

# The Lua scripting tests, only when scripting is built (ENGINE_BUILD_SCRIPTING).
if(TARGET engine_scripting)
    add_executable(scripting_tests ${SCRIPTING_TEST_SOURCES} ${TEST_HEADERS})
    target_link_libraries(scripting_tests PRIVATE engine::scripting engine::platform engine::warnings Catch2::Catch2WithMain)
    target_include_directories(scripting_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    if(MSVC)
        target_compile_options(scripting_tests PRIVATE /wd4868)
    endif()
    catch_discover_tests(scripting_tests)
endif()

# The editor overlay's smoke tests, only when the editor is built (ENGINE_BUILD_EDITOR).
if(TARGET engine_editor)
    add_executable(editor_tests ${EDITOR_TEST_SOURCES})
    target_link_libraries(editor_tests PRIVATE engine::editor engine::warnings SDL3::SDL3 Catch2::Catch2WithMain)
    if(MSVC)
        target_compile_options(editor_tests PRIVATE /wd4868)
    endif()
    # The real game assets, for the asset browser's smoke test.
    target_compile_definitions(editor_tests PRIVATE GAME_ASSETS_DIR="${PROJECT_SOURCE_DIR}/game/assets")
    catch_discover_tests(editor_tests)
endif()

# Tests for the game's own logic, kept apart from the engine tests. The game is an
# executable, so its sources (all but main.cpp) are compiled in here directly.
if(TARGET game)
    add_executable(game_tests ${GAME_TEST_SOURCES} ${GAME_TESTABLE_SOURCES})
    target_include_directories(game_tests PRIVATE ${GAME_INCLUDE_DIR})
    # The asset tests read the maze scene from the source tree, as written.
    target_compile_definitions(game_tests PRIVATE GAME_ASSETS_DIR="${PROJECT_SOURCE_DIR}/game/assets")
    target_link_libraries(game_tests PRIVATE engine::platform engine::scripting engine::warnings Catch2::Catch2WithMain)
    if(MSVC)
        target_compile_options(game_tests PRIVATE /wd4868)
    endif()
    source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/game PREFIX "tests" FILES ${GAME_TEST_SOURCES})
    source_group(TREE ${PROJECT_SOURCE_DIR}/game/src PREFIX "game" FILES ${GAME_TESTABLE_SOURCES})
    catch_discover_tests(game_tests)
endif()

# The packer tool runs on the game's real assets (and writes the pack where the build puts it).
if(TARGET engine_pack AND DEFINED PROJECT_SOURCE_DIR)
    add_test(NAME engine_pack_game_assets
        COMMAND engine_pack --no-encrypt ${PROJECT_SOURCE_DIR}/game/assets ${CMAKE_CURRENT_BINARY_DIR}/engine_pack_test.pak)
endif()
