# engine::editor: a Dear ImGui overlay for a running game (docs/editor.md). Only built when
# ENGINE_BUILD_EDITOR is ON (it is OFF by default), so a game that doesn't want it never compiles it.
# The imgui targets come from devui/, which ENGINE_BUILD_EDITOR turns on.

file(GLOB_RECURSE EDITOR_HEADERS CONFIGURE_DEPENDS include/*.hpp)
file(GLOB_RECURSE EDITOR_SOURCES CONFIGURE_DEPENDS src/*.cpp)

add_library(engine_editor STATIC ${EDITOR_SOURCES} ${EDITOR_HEADERS})
add_library(engine::editor ALIAS engine_editor)
target_include_directories(engine_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# Games write panels against ImGui, so it is public. SDL is only used inside the editor's own sources.
target_link_libraries(engine_editor PUBLIC engine::devui engine::platform imgui::imgui PRIVATE imgui::demo engine::warnings)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${EDITOR_SOURCES} ${EDITOR_HEADERS})
