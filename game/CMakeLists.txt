# Every game header and source, picked up automatically (CONFIGURE_DEPENDS re-globs on
# each build, so new files appear without editing this list).
file(GLOB_RECURSE GAME_HEADERS CONFIGURE_DEPENDS include/*.hpp)
file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS src/*.cpp)

add_executable(game ${GAME_SOURCES} ${GAME_HEADERS})
# Hide the console window in every config except Debug (Windows only; ignored elsewhere). Debug
# keeps the console so stdout/stderr output stays visible. SDL_main.h in main.cpp supplies the
# WinMain entry point a GUI-subsystem executable needs.
set_target_properties(game PROPERTIES WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>")
target_include_directories(game PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
# SDL3::SDL3 is linked directly only so main.cpp can include <SDL3/SDL_main.h>; the rest of the
# game code still goes through the engine and never touches SDL headers.
target_link_libraries(game PRIVATE engine::platform engine::scripting engine::warnings SDL3::SDL3)

# The application icon, embedded as a Windows resource (game/app_icon.rc.in). configure_file
# writes the absolute icon path into the generated .rc, so it doesn't depend on rc.exe's search path.
if(WIN32)
    # CMake already enables RC for MSVC and MinGW on Windows; this states it for every generator.
    enable_language(RC)
    set(APP_ICON_PATH "${PROJECT_SOURCE_DIR}/docs/icon/icon.ico")
    configure_file(app_icon.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc @ONLY)
    set(APP_ICON_RC ${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc)
    target_sources(game PRIVATE ${APP_ICON_RC})
endif()

# Mirror the folder layout as IDE filters: include/ and src/.
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${GAME_SOURCES} ${GAME_HEADERS})

# Where the game finds its assets. By default assets/ is copied next to the executable, for every generator and config;
# the game finds them there (engine::core::ExecutableDirectory), so it doesn't depend on the working directory. A custom
# target with no outputs runs on every build, so an edited asset is copied even when the game itself is up to date; a
# POST_BUILD step would only run when the game relinks.
#
# With -DENGINE_PACK_GAME_ASSETS=ON the assets are packed into assets.pak next to the executable instead, and the
# game reads them from that (docs/asset-packs.md). A stale assets/ folder from an earlier build is left alone but unused;
# a stale assets.pak is removed when the copy is used again.
option(ENGINE_PACK_GAME_ASSETS "Pack the game's assets into assets.pak instead of copying the folder" OFF)
#
# With ENGINE_PACK_KEY_FILE (a key file from `engine_pack --make-key`) the pack is encrypted and the key is built into
# the game, which then only opens packs made with it. The key sits in the executable, so this keeps casual
# browsing and tampering out, not a determined reverse engineer (docs/asset-packs.md). Keep the key file out of git.
set(ENGINE_PACK_KEY_FILE "" CACHE FILEPATH "Key file that encrypts the game's assets.pak (needs ENGINE_PACK_GAME_ASSETS)")
set(ENGINE_PACK_KEY_ID 1 CACHE STRING "Number that names the key (1 or more); change it when the key changes")
set(GAME_PACK_KEY_ARGS)
if(ENGINE_PACK_KEY_FILE)
    if(NOT ENGINE_PACK_GAME_ASSETS)
        message(FATAL_ERROR "ENGINE_PACK_KEY_FILE needs -DENGINE_PACK_GAME_ASSETS=ON")
    endif()
    if(NOT ENGINE_BUILD_PACKER)
        message(FATAL_ERROR "ENGINE_PACK_KEY_FILE needs the packer: turn ENGINE_BUILD_PACKER on")
    endif()
    if(NOT EXISTS "${ENGINE_PACK_KEY_FILE}")
        message(FATAL_ERROR "ENGINE_PACK_KEY_FILE ${ENGINE_PACK_KEY_FILE} doesn't exist (engine_pack --make-key <file> makes one)")
    endif()
    file(READ "${ENGINE_PACK_KEY_FILE}" GAME_PACK_KEY_HEX)
    string(STRIP "${GAME_PACK_KEY_HEX}" GAME_PACK_KEY_HEX)
    if(NOT GAME_PACK_KEY_HEX MATCHES "^[0-9a-fA-F]+$" OR NOT GAME_PACK_KEY_HEX MATCHES "^................................................................$")
        message(FATAL_ERROR "${ENGINE_PACK_KEY_FILE} isn't a key (64 hexadecimal digits)")
    endif()
    if(NOT ENGINE_PACK_KEY_ID MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "ENGINE_PACK_KEY_ID must be a whole number, 1 or more")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ENGINE_PACK_KEY_FILE}")
    target_compile_definitions(game PRIVATE GAME_PACK_KEY_HEX="${GAME_PACK_KEY_HEX}" GAME_PACK_KEY_ID=${ENGINE_PACK_KEY_ID}u)
    set(GAME_PACK_KEY_ARGS KEY_FILE "${ENGINE_PACK_KEY_FILE}" KEY_ID ${ENGINE_PACK_KEY_ID})
endif()
if(ENGINE_PACK_GAME_ASSETS AND ENGINE_BUILD_PACKER)
    engine_add_pack(game_assets
        FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/assets
        OUTPUT $<TARGET_FILE_DIR:game>/assets.pak
        ${GAME_PACK_KEY_ARGS})
else()
    if(ENGINE_PACK_GAME_ASSETS)
        message(WARNING "ENGINE_PACK_GAME_ASSETS is ON but ENGINE_BUILD_PACKER is OFF: copying the assets instead.")
    endif()
    # An assets.pak left by an earlier packed build is removed: the game prefers it to the copied folder.
    add_custom_target(game_assets
        COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:game>/assets.pak
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:game>/assets
        COMMENT "Copying game assets next to the executable"
        VERBATIM)
endif()
add_dependencies(game game_assets)

# Web build: an HTML page plus game.js/.wasm/.data, zipped for itch.io by scripts/package-web.sh. The assets folder is
# preloaded into the browser's in-memory file system at /assets, where the game looks for it next to the "executable".
if(EMSCRIPTEN)
    set_target_properties(game PROPERTIES SUFFIX ".html")
    target_link_options(game PRIVATE
        --shell-file ${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html
        --preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets@/assets
        -sALLOW_MEMORY_GROWTH=1)
    set_property(TARGET game APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html)
endif()

# For game_tests (tests/CMakeLists.txt): the game sources minus main.cpp, compiled
# straight into the test executable.
set(GAME_TESTABLE_SOURCES ${GAME_SOURCES})
list(REMOVE_ITEM GAME_TESTABLE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
set(GAME_TESTABLE_SOURCES ${GAME_TESTABLE_SOURCES} PARENT_SCOPE)
set(GAME_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include PARENT_SCOPE)

# The reference editor integration (ENGINE_BUILD_EDITOR): the game's sources again, with its own main.
if(ENGINE_BUILD_EDITOR)
    add_executable(tangle_run_editor ${GAME_TESTABLE_SOURCES} ${GAME_HEADERS} editor/main.cpp)
    set_target_properties(tangle_run_editor PROPERTIES WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>")
    target_include_directories(tangle_run_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(tangle_run_editor PRIVATE engine::editor engine::scripting engine::warnings SDL3::SDL3)
    add_custom_target(tangle_run_editor_assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:tangle_run_editor>/assets
        VERBATIM)
    # All asset targets copy into the same output folder: run them one after another, never in parallel.
    add_dependencies(tangle_run_editor tangle_run_editor_assets)
    add_dependencies(tangle_run_editor_assets game_assets)
    if(WIN32)
        target_sources(tangle_run_editor PRIVATE ${APP_ICON_RC})
    endif()
    # The editor opens and saves scenes in the source folder, so edits persist and get committed (editor/main.cpp).
    target_compile_definitions(tangle_run_editor PRIVATE TANGLE_RUN_SOURCE_SCENES="${CMAKE_CURRENT_SOURCE_DIR}/assets/scenes")
endif()

# The reference devui integration (ENGINE_BUILD_DEVUI): Tangle Run with the always-on performance widget, no editor.
if(TARGET engine_devui)
    add_executable(tangle_run_devui ${GAME_TESTABLE_SOURCES} ${GAME_HEADERS} devui/main.cpp)
    set_target_properties(tangle_run_devui PROPERTIES WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>")
    target_include_directories(tangle_run_devui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(tangle_run_devui PRIVATE engine::devui engine::scripting engine::warnings SDL3::SDL3)
    add_custom_target(tangle_run_devui_assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:tangle_run_devui>/assets
        VERBATIM)
    add_dependencies(tangle_run_devui tangle_run_devui_assets)
    add_dependencies(tangle_run_devui_assets game_assets)
    if(TARGET tangle_run_editor_assets)
        add_dependencies(tangle_run_devui_assets tangle_run_editor_assets)
    endif()
    if(WIN32)
        target_sources(tangle_run_devui PRIVATE ${APP_ICON_RC})
    endif()
endif()

# The one-off converter from a maze text file to a maze scene (game/editor/maze_to_scene.cpp).
if(ENGINE_BUILD_EDITOR)
    add_executable(maze_to_scene ${GAME_TESTABLE_SOURCES} ${GAME_HEADERS} editor/maze_to_scene.cpp)
    target_include_directories(maze_to_scene PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(maze_to_scene PRIVATE engine::platform engine::scripting engine::warnings SDL3::SDL3)
endif()
