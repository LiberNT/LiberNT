# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Display control panel tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME desk.display_modes SOURCE t_display_modes.c
            DEFINES UNICODE _UNICODE
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/dll/cpl/desk)

host_c_test(NAME desk.advanced_settings SOURCE t_advanced_settings.c
            DEFINES UNICODE _UNICODE
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/dll/cpl/desk)

host_c_test(NAME desk.device_settings SOURCE t_device_settings.c
            DEFINES UNICODE _UNICODE
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/dll/cpl/desk)
