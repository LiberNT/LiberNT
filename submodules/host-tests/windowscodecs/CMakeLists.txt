# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Imaging library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME windowscodecs.palette_average SOURCE t_palette_average.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windowscodecs ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)

host_c_test(NAME windowscodecs.metadata_readers SOURCE t_metadata_readers.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windowscodecs ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ _WIN32_WINNT=0xA00 WINVER=0xA00
            LIBS pthread)
