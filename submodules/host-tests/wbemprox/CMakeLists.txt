# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     WMI object tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wbemprox.object_text SOURCE t_object_text.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wbemprox ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_BINARY_DIR}/sdk/include/wine)
host_c_test(NAME wbemprox.class_overrides SOURCE t_class_overrides.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wbemprox/wmiclass.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wbemprox/wmibaseclass.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wbemprox ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_BINARY_DIR}/sdk/include/wine)
host_c_test(NAME wbemprox.registry_values SOURCE t_registry_values.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wbemprox ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                     ${LIBERNT_BINARY_DIR}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
