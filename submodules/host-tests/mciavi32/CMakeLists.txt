# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Video player tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME mciavi32.frame_time SOURCE t_frame_time.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/mciavi32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)
