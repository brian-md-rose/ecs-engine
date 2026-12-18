# A downstream-style project, built by CI (see the "consumer" job in .github/workflows/ci.yml), to check
# that the documented way of using the engine keeps working: FetchContent, the engine::core and
# engine::platform target names, and engine::core linking without SDL.
#
# Configure with -DECS_ENGINE_SOURCE_DIR=<path to this repository>.
cmake_minimum_required(VERSION 3.25)
project(EngineConsumer LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(ecs_engine SOURCE_DIR ${ECS_ENGINE_SOURCE_DIR})
FetchContent_MakeAvailable(ecs_engine)

# A tool with no window or audio: engine::core only.
add_executable(consumer_core main_core.cpp)
target_link_libraries(consumer_core PRIVATE engine::core)

# A game: engine::platform, which brings engine::core with it.
add_executable(consumer_platform main_platform.cpp)
target_link_libraries(consumer_platform PRIVATE engine::platform)

# ---- API guard (docs/api-stability.md) ----
# Every public header compiles on its own, as a game would include it, against the documented targets only.
# A break in a Stable header fails the build in the PR that causes it. Provisional headers get a second target
# that CI builds separately: a break there is allowed, but needs a CHANGELOG entry. Internal headers
# (core/internal/, version.hpp.in) are not checked.
set(ENGINE_INCLUDE_DIR ${ECS_ENGINE_SOURCE_DIR}/engine/include)
set(PROVISIONAL_DIRS collision grid maps content)
<<<<<<< HEAD
set(PROVISIONAL_FILES debug/debugpanel.hpp application/editorhost.hpp core/sdllog.hpp ecs/particles.hpp graphics/animator.hpp graphics/animatorgraphfile.hpp graphics/camerashake.hpp graphics/camerazones.hpp graphics/roomzone.hpp save/worldstate.hpp data/localization.hpp)
=======
set(PROVISIONAL_FILES debug/debugpanel.hpp application/editorhost.hpp core/sdllog.hpp ecs/particles.hpp graphics/animator.hpp graphics/animatorgraphfile.hpp graphics/camerashake.hpp graphics/camerazones.hpp graphics/roomzone.hpp maps/portals.hpp data/localization.hpp)
>>>>>>> origin/main

file(GLOB_RECURSE all_headers RELATIVE ${ENGINE_INCLUDE_DIR} CONFIGURE_DEPENDS ${ENGINE_INCLUDE_DIR}/*.hpp)
set(stable_headers "")
set(provisional_headers "")
foreach(header IN LISTS all_headers)
    get_filename_component(module ${header} DIRECTORY)
    if(header MATCHES "^core/internal/" OR header STREQUAL "core/typename.hpp")
        continue() # Internal (typename.hpp is a forwarding header for one release)
    elseif(module IN_LIST PROVISIONAL_DIRS OR header IN_LIST PROVISIONAL_FILES)
        list(APPEND provisional_headers ${header})
    else()
        list(APPEND stable_headers ${header})
    endif()
endforeach()

function(consumer_header_check target)
    set(sources "")
    foreach(header IN LISTS ARGN)
        string(REPLACE "/" "__" id ${header}) # "a/b_c.hpp" and "a_b/c.hpp" must not collide
        string(MAKE_C_IDENTIFIER ${id} id)
        set(source ${CMAKE_CURRENT_BINARY_DIR}/header_check/${target}_${id}.cpp)
        file(GENERATE OUTPUT ${source} CONTENT "#include \"${header}\"\n#include \"${header}\" // twice: include guard\n")
        list(APPEND sources ${source})
    endforeach()
    add_library(${target} OBJECT ${sources})
    target_link_libraries(${target} PRIVATE engine::platform)
endfunction()

consumer_header_check(consumer_stable_headers ${stable_headers})
consumer_header_check(consumer_provisional_headers ${provisional_headers})
set_target_properties(consumer_provisional_headers PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(consumer_stable_headers PRIVATE forwarding_typename.cpp)

# The deprecated forwarders for names moved into detail namespaces still give the same answers.
add_executable(consumer_forwarding forwarding_detail.cpp)
target_link_libraries(consumer_forwarding PRIVATE engine::platform)
