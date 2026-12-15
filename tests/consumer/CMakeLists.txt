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
