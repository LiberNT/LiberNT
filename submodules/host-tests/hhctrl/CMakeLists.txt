# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HTML Help viewer tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(name link_path command_line full_path_url)
    host_c_test(NAME hhctrl.${name} SOURCE t_${name}.c
                INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/hhctrl.ocx ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0x0A00 _WINSOCK2API_ _WINSOCKAPI_
                OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()
