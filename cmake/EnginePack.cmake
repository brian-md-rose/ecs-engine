# engine_add_pack(<target> FOLDER <assets folder> OUTPUT <file.pak>)
#
# A target that packs a folder of assets into one pack file with engine_pack, every time it is built (like a copy step,
# so an edited asset is picked up even when the game itself is up to date). Make the game depend on it:
#
#     engine_add_pack(game_pack FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/assets
#                               OUTPUT $<TARGET_FILE_DIR:game>/assets.pak)
#     add_dependencies(game game_pack)
#
# The game then calls engine::core::UseAssetPack on assets.pak at start-up (see docs/asset-packs.md).
# Needs ENGINE_BUILD_PACKER (on by default).
function(engine_add_pack target)
    cmake_parse_arguments(PACK "" "FOLDER;OUTPUT" "" ${ARGN})
    if(NOT PACK_FOLDER OR NOT PACK_OUTPUT)
        message(FATAL_ERROR "engine_add_pack(${target}): FOLDER and OUTPUT are required")
    endif()
    if(NOT TARGET engine_pack)
        message(FATAL_ERROR "engine_add_pack(${target}): the engine_pack tool isn't built; turn ENGINE_BUILD_PACKER on")
    endif()
    add_custom_target(${target}
        COMMAND engine_pack "${PACK_FOLDER}" "${PACK_OUTPUT}"
        COMMENT "Packing ${PACK_FOLDER} into ${PACK_OUTPUT}"
        VERBATIM)
    add_dependencies(${target} engine_pack)
endfunction()
