# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     MP3 codec tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME l3codeca.stream_size SOURCE t_stream_size.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ MPG123_NO_LARGENAME
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/l3codeca.acm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/libmpg123
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)
