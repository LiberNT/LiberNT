# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window station API host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(source "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/winsta/server.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" text)
string(FIND "${text}" "static BOOL StateServerIsSystem(" first)
if(first LESS 0)
    string(FIND "${text}" "static BOOL GetSessionCounters(" first)
endif()
string(FIND "${text}" "BOOLEAN\nWINSTAAPI WinStationGetTermSrvCountersValue(" last)
if(first LESS 0 OR last LESS first)
    message(FATAL_ERROR "Cannot locate GetSessionCounters in ${source}")
endif()
math(EXPR length "${last} - ${first}")
string(SUBSTRING "${text}" ${first} ${length} implementation)
configure_file(state_client.c.in state_client.c @ONLY)
add_executable(winsta_state_client "${CMAKE_CURRENT_BINARY_DIR}/state_client.c")
target_compile_options(winsta_state_client PRIVATE -Wall -Wextra -Werror)
add_test(NAME winsta.state_client COMMAND winsta_state_client)
