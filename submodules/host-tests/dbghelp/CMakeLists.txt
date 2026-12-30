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
