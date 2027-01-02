# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     kernelbase host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME kernelbase.path SOURCE t_path.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/kernelbase/wine ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_ _KERNELBASE_
    OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
    LIBS -Wl,--gc-sections -fsanitize=address)
