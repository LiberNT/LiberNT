# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Metadata library tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(Name table_sizes find_names column_tokens name_encoding damaged_files damaged_bytes)
    host_c_test(NAME rometadata.${Name} SOURCE t_${Name}.c
        SOURCES library.c windows.c
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/rometadata
                 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/rometadata ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
        DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
        OPTIONS -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()
