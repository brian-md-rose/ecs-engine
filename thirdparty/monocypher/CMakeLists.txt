# Monocypher 4.0.2 (Loup Vaillant, BSD-2-Clause or CC0): a small, audited crypto library in one C file. The engine
# uses XChaCha20-Poly1305 (crypto_aead_*) and BLAKE2b to encrypt asset packs (core/assetpack.hpp). Vendored as
# downloaded from https://github.com/LoupVaillant/Monocypher (tag 4.0.2, commit 0d85f98c9d9b0227e42cf795cb527dff372b40a4,
# src/monocypher.c and src/monocypher.h unchanged). The licences are in LICENCE.md.
#
# Deliberately NOT linked to engine::warnings, like stb_vorbis: it is someone else's C code.
enable_language(C)

add_library(monocypher STATIC monocypher.c)
add_library(monocypher::monocypher ALIAS monocypher)
target_include_directories(monocypher SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(MSVC)
    target_compile_options(monocypher PRIVATE /W0)
else()
    target_compile_options(monocypher PRIVATE -w)
endif()
