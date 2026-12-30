# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     XML parser tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msxml3.xpath_id SOURCE t_xpath_id.c DEFINES __WINESRC__ COM_NO_WINDOWS_H LIBXML_STATIC _WINSOCK2API_ _WINSOCKAPI_ wcsicmp=_wcsicmp
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msxml3 ${LIBERNT_BINARY_DIR}/dll/win32/msxml3
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libxml2/include)

host_extract("${CMAKE_CURRENT_BINARY_DIR}/string_buffer.h" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msxml3/node.c"
    BLOCKS "struct string_buffer" "};" "struct node_get_text_context" "};"
    FUNCTIONS string_buffer_init string_append string_buffer_cleanup string_to_bstr_slice string_to_bstr
              domnode_get_text_trim_trailing create_xpath_query_for_tagname xpath_translate_function)
host_c_test(NAME msxml3.string_buffer SOURCE t_string_buffer.c
            DEFINES __WINESRC__ COM_NO_WINDOWS_H LIBXML_STATIC _WINSOCK2API_ _WINSOCKAPI_ wcsicmp=_wcsicmp
            INCLUDES "${CMAKE_CURRENT_BINARY_DIR}" ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msxml3
                     ${LIBERNT_BINARY_DIR}/dll/win32/msxml3
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine ${LIBERNT_BINARY_DIR}/sdk/include/wine
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libxml2/include
            SOURCES "${CMAKE_CURRENT_BINARY_DIR}/string_buffer.h")
