# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Trust provider tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wintrust.oid_length SOURCE t_oid_length.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wintrust ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS WINVER=0xA00 _WIN32_WINNT=0xA00)
host_c_test(NAME wintrust.cut_items SOURCE t_cut_items.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wintrust ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS WINVER=0xA00 _WIN32_WINNT=0xA00
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME wintrust.ber_forms SOURCE t_ber_forms.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wintrust ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS WINVER=0xA00 _WIN32_WINNT=0xA00
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
