# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     G.711 codec tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msg711.formats SOURCE t_formats.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msg711.acm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fsanitize-recover=address -ffunction-sections -fdata-sections LIBS -fsanitize=address -Wl,--gc-sections)
