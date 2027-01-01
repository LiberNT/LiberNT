# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D 9 video acceleration tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dxva2.device_handles SOURCE t_device_handles.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/dxva2 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine)
