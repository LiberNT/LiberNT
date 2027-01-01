# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     User manager control panel tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(kind user group)
    host_c_test(NAME usrmgr.${kind}_properties SOURCE t_${kind}_properties.c
                DEFINES UNICODE _UNICODE WINE_NO_TRACE_MSGS
                INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../desk/include
                         ${LIBERNT_HOST_SOURCE_ROOT}/dll/cpl/usrmgr
                         ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine)
endforeach()
