# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RDP server session broker host tests
# COPYRIGHT:   Copyright 2026 LiberNT

# broker.c uses no FreeRDP header, so its test does not need the FreeRDP payload that the rdpserver target waits for
host_c_test(NAME rdpserver.connect_console SOURCE t_connect_console.c COMPONENT services
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/subsys)
host_c_test(NAME rdpserver.display_interface SOURCE t_display_interface.c COMPONENT rdpserver DEFINES _POSIX_C_SOURCE=200809L WINPR_CRT_H)

set(state_source "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver/sessionstate.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${state_source}")
file(READ "${state_source}" implementation)
string(FIND "${implementation}" "#include <remoteconsole.h>\n" first)
if(first LESS 0)
    message(FATAL_ERROR "Cannot locate SessionStateUserSid in ${state_source}")
endif()
math(EXPR first "${first} + 27")
string(SUBSTRING "${implementation}" ${first} -1 implementation)
configure_file(state_client.c.in state_client.c @ONLY)
add_executable(rdpserver_state_client "${CMAKE_CURRENT_BINARY_DIR}/state_client.c")
target_compile_options(rdpserver_state_client PRIVATE -Wall -Wextra -Werror)
add_test(NAME rdpserver.state_client COMMAND rdpserver_state_client)
