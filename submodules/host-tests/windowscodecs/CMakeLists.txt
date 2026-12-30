# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Imaging library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME windowscodecs.palette_average SOURCE t_palette_average.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windowscodecs ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)

set(DecoderSource "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windowscodecs/decoder.c")
host_extract("${CMAKE_CURRENT_BINARY_DIR}/metadata_types.h" SOURCE "${DecoderSource}"
    BLOCKS "typedef struct CommonDecoder CommonDecoder" "typedef struct CommonDecoder CommonDecoder"
           "struct metadata_block_reader" "}" "typedef struct CommonDecoder {" "} CommonDecoder")
host_extract("${CMAKE_CURRENT_BINARY_DIR}/metadata_readers.h" SOURCE "${DecoderSource}"
    FUNCTIONS metadata_block_reader_initialize metadata_block_reader_cleanup metadata_block_reader_initialize_metadata)
host_c_test(NAME windowscodecs.metadata_readers SOURCE t_metadata_readers.c
            SOURCES "${CMAKE_CURRENT_BINARY_DIR}/metadata_types.h" "${CMAKE_CURRENT_BINARY_DIR}/metadata_readers.h"
            INCLUDES "${CMAKE_CURRENT_BINARY_DIR}" ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windowscodecs ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ LIBS pthread)
