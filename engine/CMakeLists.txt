# Two libraries (see docs/babel-support.md, PR 11.0):
#
#   engine::core    The ECS, data, text, input types, draw batching and everything else that needs no
#                   platform. It does NOT link SDL and has no SDL include path, so an SDL include there
#                   fails the build. Headless tools (a simulator) link just this.
#   engine::platform  The platform: SDL window, renderer, audio device, image files, the application loop
#                   and the debug panel. It links engine::core publicly, so a game links just this one.
#                   (It was called engine::engine before the split.)
#
# Headers all live in include/ and are shared; only the sources are split.

file(GLOB_RECURSE ENGINE_HEADERS CONFIGURE_DEPENDS include/*.hpp)

# The sources that need SDL (or the code built on them). Everything else under src/ is core.
# Paths are relative to src/.
set(ENGINE_PLATFORM_SOURCE_NAMES
    application/application.cpp
    audio/audiodevice.cpp
    audio/music.cpp
    audio/soundfile.cpp
    core/paths.cpp
    content/sheetcheck.cpp
    core/sdllog.cpp
    debug/debugpanel.cpp
    graphics/imagefile.cpp
    graphics/renderer.cpp
    graphics/renderer2d.cpp
    graphics/sheetmanifest.cpp
    graphics/spritelibraryfile.cpp
    graphics/window.cpp)

# Every source, picked up automatically (CONFIGURE_DEPENDS re-globs on each build, so new files appear
# without editing this list; a new file is core unless it is added to the platform list above).
file(GLOB_RECURSE ENGINE_ALL_SOURCES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/src src/*.cpp)
set(ENGINE_CORE_SOURCES ${ENGINE_ALL_SOURCES})
list(REMOVE_ITEM ENGINE_CORE_SOURCES ${ENGINE_PLATFORM_SOURCE_NAMES})
list(TRANSFORM ENGINE_CORE_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/src/)
set(ENGINE_PLATFORM_SOURCES ${ENGINE_PLATFORM_SOURCE_NAMES})
list(TRANSFORM ENGINE_PLATFORM_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/src/)
foreach(platform_source IN LISTS ENGINE_PLATFORM_SOURCES)
    if(NOT EXISTS ${platform_source})
        message(FATAL_ERROR "engine/CMakeLists.txt lists ${platform_source} as a platform source, but it doesn't exist.")
    endif()
endforeach()

# Guard against a platform file being left in the core list by mistake: engine::core has no SDL include
# path, so an SDL include in a core source would otherwise only fail later, on a build. Fail at configure
# time, with the fix, instead.
foreach(core_source IN LISTS ENGINE_CORE_SOURCES)
    file(STRINGS ${core_source} sdl_include REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"]SDL3?[/_.]")
    if(NOT "${sdl_include}" STREQUAL "")
        message(FATAL_ERROR "${core_source} includes SDL, but is built into engine::core, which has no SDL. "
                            "Add it to ENGINE_PLATFORM_SOURCE_NAMES in engine/CMakeLists.txt.")
    endif()
endforeach()

# ---- engine::core ----
add_library(engine_core STATIC ${ENGINE_CORE_SOURCES} ${ENGINE_HEADERS})
add_library(engine::core ALIAS engine_core)

# ENGINE_ASSERT is active in Debug builds only. PUBLIC so every target that
# includes engine headers sees the same setting.
target_compile_definitions(engine_core PUBLIC $<$<CONFIG:Debug>:ENGINE_ENABLE_ASSERTS>)
target_include_directories(engine_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(engine_core PUBLIC cxx_std_20)
target_link_libraries(engine_core PRIVATE engine::warnings monocypher::monocypher)

# Where ScreenshotDirectory looks first: the repository's screenshot folder. Only Debug (and RelWithDebInfo)
# builds get it: Release and MinSizeRel always use the user's save folder, so a build you ship never writes into
# a source tree. When the engine is fetched by another project the default is empty (a game sets its own folder).
# Set -DENGINE_SCREENSHOT_DIR= (empty) to turn it off in every configuration.
if(ENGINE_IS_TOP_LEVEL)
    set(engine_default_screenshot_dir "${PROJECT_SOURCE_DIR}/screenshot")
else()
    set(engine_default_screenshot_dir "") # fetched by a game: never write into the engine's source
endif()
set(ENGINE_SCREENSHOT_DIR "${engine_default_screenshot_dir}" CACHE PATH "Folder F9 screenshots go to in Debug builds; empty for none")
target_compile_definitions(
    engine_core PRIVATE
    ENGINE_SCREENSHOT_DIR="$<$<NOT:$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>>:${ENGINE_SCREENSHOT_DIR}>")

# Generated version header (<core/version.hpp>), filled in from project(... VERSION ...).
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/include/core/version.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/core/version.hpp
    @ONLY)
target_include_directories(engine_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>)
set_target_properties(engine_core PROPERTIES VERSION ${PROJECT_VERSION})

# ---- engine::platform ----
add_library(engine_platform STATIC ${ENGINE_PLATFORM_SOURCES})
add_library(engine::platform ALIAS engine_platform)
target_link_libraries(engine_platform PUBLIC engine::core)
# SDL3 is PRIVATE: only the platform .cpp files may include SDL headers (the game links SDL3 itself
# just for SDL_main.h in main.cpp). The game still links SDL through the platform library, since it is a
# static library.
target_link_libraries(engine_platform PRIVATE engine::warnings SDL3::SDL3 stb_vorbis::stb_vorbis)
set_target_properties(engine_platform PROPERTIES VERSION ${PROJECT_VERSION})

# Mirror the folder layout as IDE filters: include/ and src/.
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${ENGINE_CORE_SOURCES} ${ENGINE_PLATFORM_SOURCES} ${ENGINE_HEADERS})
