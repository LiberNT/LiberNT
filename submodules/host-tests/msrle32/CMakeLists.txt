# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run length video codec tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msrle32.color_table SOURCE t_color_table.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msrle32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address LIBS -fsanitize=address)
host_c_test(NAME msrle32.input_depth SOURCE t_input_depth.c DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msrle32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address LIBS -fsanitize=address)
