# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Script host object tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wshom.shortcut_name SOURCE t_shortcut_name.c
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wshom.ocx/guid.c ../shelllink/guids.c
            DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wshom.ocx ${LIBERNT_BINARY_DIR}/dll/win32/wshom.ocx
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
