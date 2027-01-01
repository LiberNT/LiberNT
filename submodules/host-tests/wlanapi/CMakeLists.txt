# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wireless LAN API host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wlanapi.notification SOURCE t_notification.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wlanapi ${LIBERNT_BINARY_DIR}/dll/win32/wlanapi
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    OPTIONS -O0 LIBS pthread)
