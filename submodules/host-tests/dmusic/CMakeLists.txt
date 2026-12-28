# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Texts of DirectMusic files
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/dmusic_chunk_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/directx/wine/dmusic/dmobject.c
    FUNCTIONS stream_chunk_get_wstr)
add_executable(dmusic_chunk_string t_chunk_string.c ${CMAKE_CURRENT_BINARY_DIR}/dmusic_chunk_code.h)
target_compile_definitions(dmusic_chunk_string PRIVATE __LIBERNT__)
target_compile_options(dmusic_chunk_string PRIVATE -std=gnu11 -g -O1 -Wall -fshort-wchar -fsanitize=address -fno-omit-frame-pointer)
target_link_options(dmusic_chunk_string PRIVATE -fsanitize=address)
target_include_directories(dmusic_chunk_string PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME dmusic.chunk_string COMMAND dmusic_chunk_string)
