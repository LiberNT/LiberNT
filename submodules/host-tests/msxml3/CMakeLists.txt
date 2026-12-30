# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     XML parser tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msxml3.xpath_id SOURCE t_xpath_id.c DEFINES __WINESRC__ COM_NO_WINDOWS_H LIBXML_STATIC _WINSOCK2API_ _WINSOCKAPI_ wcsicmp=_wcsicmp
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msxml3 ${LIBERNT_BINARY_DIR}/dll/win32/msxml3
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libxml2/include)

host_c_test(NAME msxml3.string_buffer SOURCE t_string_buffer.c
            DEFINES __WINESRC__ _WINE COM_NO_WINDOWS_H LIBXML_STATIC _WINSOCK2API_ _WINSOCKAPI_ wcsicmp=_wcsicmp
                    _WIN32_WINNT=0xA00 WINVER=0xA00
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msxml3 ${LIBERNT_BINARY_DIR}/dll/win32/msxml3
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libxml2/include
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/libxslt)
