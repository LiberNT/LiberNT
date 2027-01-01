# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Texts of DirectMusic files
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dmusic.chunk_string SOURCE t_chunk_string.c COMPONENT dmusic
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME dmusic.wave_file SOURCE t_wave_file.c
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmusic/dmobject.c
    DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dmusic ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
             ${LIBERNT_BINARY_DIR}/sdk/include/wine
    OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)
