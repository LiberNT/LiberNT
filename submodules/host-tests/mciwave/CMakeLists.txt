# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wave player tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME mciwave.block_size SOURCE t_block_size.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/mciwave ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections,--wrap=malloc,--wrap=free)
