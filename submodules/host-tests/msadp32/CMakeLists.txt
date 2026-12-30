# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     MS ADPCM codec tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msadp32.block_size SOURCE t_block_size.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msadp32.acm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -ffunction-sections -fdata-sections LIBS -fsanitize=address -Wl,--gc-sections)

host_c_test(NAME msadp32.bad_block SOURCE t_bad_block.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msadp32.acm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -ffunction-sections -fdata-sections LIBS -fsanitize=address -Wl,--gc-sections)
