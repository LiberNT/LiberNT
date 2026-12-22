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

function(rdpserver_extract variable path first_text last_text)
    file(READ "${path}" text)
    string(FIND "${text}" "${first_text}" first)
    string(FIND "${text}" "${last_text}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot locate ${first_text} in ${path}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${text}" ${first} ${length} text)
    set(${variable} "${text}" PARENT_SCOPE)
endfunction()

set(server "${REACTOS_HOST_SOURCE_ROOT}/base/services/rdpserver/rdpserver.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${server}")
rdpserver_extract(agent_struct "${source}" "struct AGENT\n{" "static BROKER_LOG Log;")
rdpserver_extract(broker_notice "${source}" "LONG AgentTakeOver(" "BOOL AgentBusy(")
rdpserver_extract(broker_question "${source}" "AGENT *BrokerConnectQuestion(" "void BrokerDisconnect(")
rdpserver_extract(broker_end "${source}" "void AgentEndQuestion(" "UINT32 AgentDropInfo(")
rdpserver_extract(broker_session "${source}" "DWORD AgentSession(" "void AgentAbandon(")
rdpserver_extract(attach "${server}" "static UINT32 AttachAgent(" "static BOOL ProbeOpenH264(")
configure_file(logon_notice.c.in logon_notice.c @ONLY)
add_executable(rdpserver_logon_notice "${CMAKE_CURRENT_BINARY_DIR}/logon_notice.c")
target_compile_options(rdpserver_logon_notice PRIVATE -Wall -Wextra -Werror -Wno-unused-function)
add_test(NAME rdpserver.logon_notice COMMAND rdpserver_logon_notice)

set(winlogon "${REACTOS_HOST_SOURCE_ROOT}/base/system/winlogon/remote.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${winlogon}")
rdpserver_extract(contention "${winlogon}" "/* The client of this session is told about the active user it would bump"
                  "/* Signing in at the console as a user who has another session")
rdpserver_extract(connect "${winlogon}" "static\nDWORD\nConnectRemote("
                  "static\nVOID\nUnlockForClient(\n    _In_ PWLSESSION Session,\n    _In_ BOOL bLocked)\n{")
configure_file(winlogon_notice.c.in winlogon_notice.c @ONLY)
add_executable(rdpserver_winlogon_notice "${CMAKE_CURRENT_BINARY_DIR}/winlogon_notice.c")
target_compile_options(rdpserver_winlogon_notice PRIVATE -Wall -Wextra -Werror -Wno-unused-function
                       -Wno-missing-field-initializers)
add_test(NAME rdpserver.winlogon_notice COMMAND rdpserver_winlogon_notice)
