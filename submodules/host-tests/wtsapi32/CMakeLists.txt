# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Terminal services API host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(source "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/wtsapi32/wtsapi32.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" text)

function(wtsapi32_extract variable first_text last_text)
    string(FIND "${text}" "${first_text}" first)
    if(first LESS 0)
        message(FATAL_ERROR "Cannot locate ${first_text} in ${source}")
    endif()
    string(LENGTH "${first_text}" skip)
    math(EXPR first "${first} + ${skip}")
    string(SUBSTRING "${text}" ${first} -1 rest)
    string(FIND "${rest}" "${last_text}" last)
    if(last LESS 0)
        message(FATAL_ERROR "Cannot locate ${last_text} in ${source}")
    endif()
    string(SUBSTRING "${rest}" 0 ${last} part)
    set(${variable} "${${variable}}${part}\n" PARENT_SCOPE)
endfunction()

set(implementation "")
wtsapi32_extract(implementation " *                WTSConnectSessionW  (WTSAPI32.@)\n */\n#ifdef __LIBERNT__\n"
                 "BOOL WINAPI WTSConnectSessionW(")
wtsapi32_extract(implementation "/* The local session manager in session 0 keeps the user and the remote connection of each session */\n"
                 "static BOOL wts_query_session_state(")
configure_file(server_pipe.c.in server_pipe.c @ONLY)
add_executable(wtsapi32_server_pipe "${CMAKE_CURRENT_BINARY_DIR}/server_pipe.c")
target_compile_options(wtsapi32_server_pipe PRIVATE -Wall -Wextra -Werror -Wno-unused-function -Wno-missing-field-initializers)
add_test(NAME wtsapi32.server_pipe COMMAND wtsapi32_server_pipe)
