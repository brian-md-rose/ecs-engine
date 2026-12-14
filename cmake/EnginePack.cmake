# engine_add_pack(<target> FOLDER <assets folder> OUTPUT <file.pak>)
#
# A target that packs a folder of assets into one pack file with engine_pack, every time it is built (like a copy step,
# so an edited asset is picked up even when the game itself is up to date). Make the game depend on it:
#
#     engine_add_pack(game_pack FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/assets
#                               OUTPUT $<TARGET_FILE_DIR:game>/assets.pak)
#     add_dependencies(game game_pack)
#
# Optional: KEY_FILE <file> KEY_ID <n> encrypts the pack (engine_pack --make-key creates a key file); without them
# the pack is plain.
# The game then calls engine::core::UseAssetPack on assets.pak at start-up (see docs/asset-packs.md).
# Needs ENGINE_BUILD_PACKER (on by default).
function(engine_add_pack target)
    cmake_parse_arguments(PACK "" "FOLDER;OUTPUT;KEY_FILE;KEY_ID" "" ${ARGN})
    if(NOT PACK_FOLDER OR NOT PACK_OUTPUT)
        message(FATAL_ERROR "engine_add_pack(${target}): FOLDER and OUTPUT are required")
    endif()
    if(NOT TARGET engine_pack)
        message(FATAL_ERROR "engine_add_pack(${target}): the engine_pack tool isn't built; turn ENGINE_BUILD_PACKER on")
    endif()
    set(PACK_KEY_ARGS)
    if(PACK_KEY_FILE)
        if(NOT PACK_KEY_ID)
            message(FATAL_ERROR "engine_add_pack(${target}): KEY_FILE needs KEY_ID")
        endif()
        set(PACK_KEY_ARGS --key "${PACK_KEY_FILE}" --key-id "${PACK_KEY_ID}")
    endif()
    if(NOT PACK_KEY_ARGS)
        set(PACK_KEY_ARGS --no-encrypt) # a plain pack, as it always was; give KEY_FILE for an encrypted one
    endif()
    add_custom_target(${target}
        COMMAND engine_pack ${PACK_KEY_ARGS} "${PACK_FOLDER}" "${PACK_OUTPUT}"
        COMMENT "Packing ${PACK_FOLDER} into ${PACK_OUTPUT}"
        VERBATIM)
    add_dependencies(${target} engine_pack)
endfunction()
