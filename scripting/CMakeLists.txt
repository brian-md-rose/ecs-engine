# Optional dependencies are fetched only when scripting is explicitly enabled. Exact tags keep
# the source revisions reproducible across Windows and Linux.
enable_language(C) # Lua is C; the top-level project only enables C++, and SDL enables C in its own scope.

include(FetchContent)
FetchContent_Declare(lua
    GIT_REPOSITORY https://github.com/lua/lua.git
    GIT_TAG        v5.4.8
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(lua)

set(LUA_SOURCES
    ${lua_SOURCE_DIR}/lapi.c
    ${lua_SOURCE_DIR}/lauxlib.c
    ${lua_SOURCE_DIR}/lbaselib.c
    ${lua_SOURCE_DIR}/lcode.c
    ${lua_SOURCE_DIR}/lcorolib.c
    ${lua_SOURCE_DIR}/lctype.c
    ${lua_SOURCE_DIR}/ldblib.c
    ${lua_SOURCE_DIR}/ldebug.c
    ${lua_SOURCE_DIR}/ldo.c
    ${lua_SOURCE_DIR}/ldump.c
    ${lua_SOURCE_DIR}/lfunc.c
    ${lua_SOURCE_DIR}/lgc.c
    ${lua_SOURCE_DIR}/linit.c
    ${lua_SOURCE_DIR}/liolib.c
    ${lua_SOURCE_DIR}/llex.c
    ${lua_SOURCE_DIR}/lmathlib.c
    ${lua_SOURCE_DIR}/lmem.c
    ${lua_SOURCE_DIR}/loadlib.c
    ${lua_SOURCE_DIR}/lobject.c
    ${lua_SOURCE_DIR}/lopcodes.c
    ${lua_SOURCE_DIR}/loslib.c
    ${lua_SOURCE_DIR}/lparser.c
    ${lua_SOURCE_DIR}/lstate.c
    ${lua_SOURCE_DIR}/lstring.c
    ${lua_SOURCE_DIR}/lstrlib.c
    ${lua_SOURCE_DIR}/ltable.c
    ${lua_SOURCE_DIR}/ltablib.c
    ${lua_SOURCE_DIR}/ltm.c
    ${lua_SOURCE_DIR}/lundump.c
    ${lua_SOURCE_DIR}/lutf8lib.c
    ${lua_SOURCE_DIR}/lvm.c
    ${lua_SOURCE_DIR}/lzio.c)
add_library(engine_lua STATIC ${LUA_SOURCES})
add_library(engine::lua ALIAS engine_lua)
target_include_directories(engine_lua SYSTEM PUBLIC ${lua_SOURCE_DIR})
# Debug builds check every Lua C API call (stack space, valid indices), so a binding that overruns the Lua stack
# fails loudly in tests on every platform instead of corrupting memory on one.
target_compile_definitions(engine_lua PUBLIC $<$<CONFIG:Debug>:LUA_USE_APICHECK>)
set_target_properties(engine_lua PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON FOLDER "ThirdParty")
if(WIN32)
    target_compile_definitions(engine_lua PRIVATE LUA_USE_WINDOWS)
elseif(UNIX AND NOT APPLE)
    target_link_libraries(engine_lua PUBLIC m)
endif()

set(SOL2_BUILD_LUA OFF CACHE BOOL "Build sol2's separate Lua copy" FORCE)
set(SOL2_LUA_VERSION "5.4.8" CACHE STRING "Lua version used by sol2" FORCE)
set(SOL2_TESTS OFF CACHE BOOL "Build sol2 tests" FORCE)
set(SOL2_ENABLE_INSTALL OFF CACHE BOOL "Install sol2 from this subproject" FORCE)
FetchContent_Declare(sol2
    GIT_REPOSITORY https://github.com/ThePhD/sol2.git
    GIT_TAG        v3.5.0
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(sol2)

add_library(engine_scripting
    src/scriptmanager.cpp
    src/scriptbindings.cpp
    src/scriptreload.cpp
    src/scripteffects.cpp
    src/scripthierarchy.cpp
    src/scriptgame.cpp
    src/scriptextras.cpp
    src/scriptstate.cpp
    include/scripting/scriptcomponent.hpp
    include/scripting/scriptmanager.hpp
    include/scripting/scriptstate.hpp)
add_library(engine::scripting ALIAS engine_scripting)
target_include_directories(engine_scripting PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(engine_scripting PUBLIC cxx_std_20)
target_link_libraries(engine_scripting PUBLIC engine::core engine::lua sol2::sol2 PRIVATE engine::warnings)
set_target_properties(engine_scripting PROPERTIES VERSION ${PROJECT_VERSION} FOLDER "Engine")
