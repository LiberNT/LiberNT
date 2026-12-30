# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise interface snapshots and route collection in IP Helper
# COPYRIGHT:   Copyright 2026 LiberNT

# Keep the SDK winioctl.h ahead of the Wine compatibility header.
set(iphlpapi_includes ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/tdilib)
set(iphlpapi_defines _POSIX_C_SOURCE=200809L WINVER=0xA00 _WIN32_WINNT=0xA00 UNICODE _UNICODE WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME iphlpapi.interface_set SOURCE interface_set.c
    DEFINES ${iphlpapi_defines} INCLUDES ${iphlpapi_includes})
host_c_test(NAME iphlpapi.interface_snapshot SOURCE interface_snapshot.c
    DEFINES ${iphlpapi_defines} INCLUDES ${iphlpapi_includes})
host_c_test(NAME iphlpapi.route_table SOURCE route_table.c
    DEFINES ${iphlpapi_defines} INCLUDES ${iphlpapi_includes}
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/iphlpapi/ifenum_reactos.c)
host_c_test(NAME iphlpapi.routes SOURCE routes.c
    DEFINES ${iphlpapi_defines} INCLUDES ${iphlpapi_includes})
