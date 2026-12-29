# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     JScript engine host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(JSCRIPT_SOURCE_DIR ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/jscript)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/strbuf.h" SOURCE ${JSCRIPT_SOURCE_DIR}/string.c
             FUNCTIONS strbuf_ensure_size strbuf_append strbuf_append_jsstr)
add_executable(jscript_string_buffer t_string_buffer.c "${CMAKE_CURRENT_BINARY_DIR}/strbuf.h")
target_include_directories(jscript_string_buffer PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(jscript_string_buffer PRIVATE -std=gnu11 -g -O1 -fshort-wchar -Wall -Wextra -Werror)
add_test(NAME jscript.string_buffer COMMAND jscript_string_buffer)
set_tests_properties(jscript.string_buffer PROPERTIES TIMEOUT 60)
