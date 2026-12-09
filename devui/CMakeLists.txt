# engine::devui: Dear ImGui for a running game, without the editor (docs/devui.md). Built when
# ENGINE_BUILD_DEVUI is ON, which ENGINE_BUILD_EDITOR turns on too. Both are OFF by default, so a game
# that wants neither never compiles ImGui.

if(NOT EXISTS ${PROJECT_SOURCE_DIR}/thirdparty/imgui/imgui.h)
    message(FATAL_ERROR "thirdparty/imgui is empty, and ENGINE_BUILD_DEVUI or ENGINE_BUILD_EDITOR is ON. In this repository run: git submodule update --init thirdparty/imgui. From another project, add thirdparty/imgui to GIT_SUBMODULES in FetchContent_Declare (docs/new-game.md).")
endif()

# Dear ImGui and its SDL3 and SDL_Renderer backends, someone else's code, so no engine warning flags.
set(IMGUI_DIR ${PROJECT_SOURCE_DIR}/thirdparty/imgui)
add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
add_library(imgui::imgui ALIAS imgui)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_features(imgui PUBLIC cxx_std_20)
# Leave out the obsolete API, so code written against it fails to build here rather than in a later update.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

# ImGui::ShowDemoWindow, on its own: only the editor's "ImGui demo" menu item uses it, so a game that
# links just devui does not compile it.
add_library(imgui_demo STATIC ${IMGUI_DIR}/imgui_demo.cpp)
add_library(imgui::demo ALIAS imgui_demo)
target_link_libraries(imgui_demo PUBLIC imgui::imgui)

if(MSVC)
    target_compile_options(imgui PRIVATE /W0)
    target_compile_options(imgui_demo PRIVATE /W0)
else()
    target_compile_options(imgui PRIVATE -w)
    target_compile_options(imgui_demo PRIVATE -w)
endif()
