# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the IFMON interface command with failed output
# COPYRIGHT:   Copyright 2026 LiberNT

set(ifmon "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/ifmon")
set(types "${CMAKE_CURRENT_BINARY_DIR}/tag-types.h")
set(command "${CMAKE_CURRENT_BINARY_DIR}/show-interface.h")
host_extract("${types}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/netsh.h"
    BLOCKS "#define NETSH_ERROR_BASE" "} NS_REQS" "typedef struct _TAG_TYPE" "} TAG_TYPE")
host_extract("${command}" SOURCE "${ifmon}/interface.c"
    BLOCKS "typedef struct _LAN_INTERFACE" "} LAN_INTERFACE"
    FUNCTIONS LoadWord PrintLanInterface ShowInterface)
add_executable(ifmon_output output.c "${types}" "${command}")
target_include_directories(ifmon_output PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ifmon}")
add_test(NAME ifmon.output COMMAND ifmon_output)
