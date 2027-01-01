# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     COM activation host tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME combase.server_launch SOURCE t_server_launch.c COMPONENT combase TIMEOUT 10)

host_c_test(NAME combase.server_path SOURCE t_server_path.c SOURCES ../shelllink/guids.c
            DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ _ROAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/combase ${LIBERNT_BINARY_DIR}/dll/win32/combase
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
