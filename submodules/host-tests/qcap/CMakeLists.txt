# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectShow capture library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME qcap.avi_mux SOURCE t_avi_mux.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/qcap ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
