# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RDP server session broker host tests
# COPYRIGHT:   Copyright 2026 LiberNT

# broker.c uses no FreeRDP header, so its test does not need the FreeRDP payload that the rdpserver target waits for
host_c_test(NAME rdpserver.connect_console SOURCE t_connect_console.c COMPONENT services
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/subsys)
host_c_test(NAME rdpserver.display_interface SOURCE t_display_interface.c COMPONENT rdpserver DEFINES _POSIX_C_SOURCE=200809L WINPR_CRT_H)

file(READ "${source}" implementation)
string(FIND "${implementation}" "static DWORD WINAPI SessionManagerMain(" first)
string(FIND "${implementation}" "static BOOL SessionExists(" last)
if(first LESS 0 OR last LESS first)
    message(FATAL_ERROR "Cannot locate SessionManagerMain in ${source}")
endif()
math(EXPR length "${last} - ${first}")
string(SUBSTRING "${implementation}" ${first} ${length} implementation)
configure_file(session_manager.c.in session_manager.c @ONLY)
add_executable(rdpserver_session_manager "${CMAKE_CURRENT_BINARY_DIR}/session_manager.c")
target_compile_options(rdpserver_session_manager PRIVATE -Wall -Wextra -Werror)
add_test(NAME rdpserver.session_manager COMMAND rdpserver_session_manager)
