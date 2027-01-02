# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Debug help library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dbghelp.minidump_module_growth SOURCE t_minidump_module_growth.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME dbghelp.long_paths SOURCE t_long_paths.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.dwarf_expression_stack SOURCE t_dwarf_expression_stack.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.dwarf_enum_array SOURCE t_dwarf_enum_array.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME dbghelp.long_image_name SOURCE t_long_image_name.c COMPONENT dbghelp
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/dbghelp/module.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/dbghelp/storage.c
            DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS stricmp=_stricmp wcsicmp=_wcsicmp wcsnicmp=_wcsnicmp wcsdup=_wcsdup
            OPTIONS "SHELL:-include wctype.h" -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.pdb_lines SOURCE t_pdb_lines.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
            LIBS -Wl,--gc-sections -fsanitize=address)
host_c_test(NAME dbghelp.symbol_lines SOURCE t_symbol_lines.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -ffunction-sections -fdata-sections -fsanitize=address -fno-omit-frame-pointer
            LIBS -Wl,--gc-sections -fsanitize=address)
host_c_test(NAME dbghelp.make_path SOURCE t_make_path.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.sessions SOURCE t_sessions.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS wcsnicmp=_wcsnicmp
            OPTIONS -ftrivial-auto-var-init=pattern -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.stabs SOURCE t_stabs.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/storage.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/symbol.c
                    ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/type.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/source.c
            OPTIONS -Wno-error=implicit-function-declaration -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.pdb SOURCE t_pdb.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/storage.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/symbol.c
                    ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/type.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/source.c
            OPTIONS -Wno-error=implicit-function-declaration -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME dbghelp.codeview_ranges SOURCE t_codeview_ranges.c COMPONENT dbghelp
            DEFINES _WINSOCK2API_ _WINSOCKAPI_
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/storage.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/symbol.c
                    ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/type.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/dbghelp/source.c
            OPTIONS -Wno-error=implicit-function-declaration -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
