# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Certificate library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME crypt32.cut_items SOURCE t_cut_items.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/crypt32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
            LIBS -fsanitize=address -Wl,--gc-sections)
