# PROJECT:     LiberNT Build System
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build the bzip2 library for the RDP server from the bzip2 feed
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

set(BZIP2_SOURCE_DIR "${REACTOS_SOURCE_DIR}/submodules/bzip2")
if(NOT EXISTS "${BZIP2_SOURCE_DIR}/bzlib.c")
    message(FATAL_ERROR "bzip2: the bzip2 feed is not checked out. "
        "Run scripts/feeds update bzip2, or use -DRDPSERVER_FROM_SOURCE=OFF.")
endif()

list(APPEND SOURCE
    blocksort.c
    bzlib.c
    compress.c
    crctable.c
    decompress.c
    huffman.c
    randtable.c)
list(TRANSFORM SOURCE PREPEND "${BZIP2_SOURCE_DIR}/")

add_library(bzip2 ${SOURCE})
target_include_directories(bzip2 PUBLIC ${BZIP2_SOURCE_DIR})
target_compile_definitions(bzip2 PUBLIC BZ_NO_STDIO)
if(NOT MSVC)
    target_compile_options(bzip2 PRIVATE -w)
endif()
add_dependencies(bzip2 psdk)
