# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RDP server session broker host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(source "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver/broker.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" implementation)
string(FIND "${implementation}" "static DWORD ConnectSessionTo(" first)
string(FIND "${implementation}" "static void SessionControl(" last)
if(first LESS 0 OR last LESS first)
    message(FATAL_ERROR "Cannot locate ConnectSessionTo in ${source}")
endif()
math(EXPR length "${last} - ${first}")
string(SUBSTRING "${implementation}" ${first} ${length} implementation)
configure_file(connect_console.c.in connect_console.c @ONLY)
add_executable(rdpserver_connect_console "${CMAKE_CURRENT_BINARY_DIR}/connect_console.c")
target_compile_options(rdpserver_connect_console PRIVATE -Wall -Wextra -Werror)
add_test(NAME rdpserver.connect_console COMMAND rdpserver_connect_console)

host_c_test(NAME rdpserver.display_interface SOURCE t_display_interface.c COMPONENT rdpserver DEFINES _POSIX_C_SOURCE=200809L WINPR_CRT_H)

file(READ "${source}" implementation)
string(FIND "${implementation}" "static void SessionControl(" first)
string(FIND "${implementation}" "static SOCKET Listen(" last)
if(first LESS 0 OR last LESS first)
    message(FATAL_ERROR "Cannot locate SessionControlMain in ${source}")
endif()
math(EXPR length "${last} - ${first}")
string(SUBSTRING "${implementation}" ${first} ${length} implementation)
configure_file(session_control.c.in session_control.c @ONLY)
add_executable(rdpserver_session_control "${CMAKE_CURRENT_BINARY_DIR}/session_control.c")
target_compile_options(rdpserver_session_control PRIVATE -Wall -Wextra -Werror -Wno-unused-function)
add_test(NAME rdpserver.session_control COMMAND rdpserver_session_control)
