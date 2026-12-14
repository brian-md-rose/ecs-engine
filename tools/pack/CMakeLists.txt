# engine_pack: the asset packer (tools/pack/main.cpp). It needs only engine::core, so it builds without SDL
# and runs on a build machine that has no display or sound.
add_executable(engine_pack main.cpp)
target_link_libraries(engine_pack PRIVATE engine::core engine::warnings)
