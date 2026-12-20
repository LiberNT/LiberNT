# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the NetShell argument parser without registering a helper
# COPYRIGHT:   Copyright 2026 LiberNT

set(types "${CMAKE_CURRENT_BINARY_DIR}/tag-types.h")
set(parser "${CMAKE_CURRENT_BINARY_DIR}/tag-parser.h")
host_extract("${types}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/netsh.h"
    BLOCKS "#define NETSH_ERROR_BASE" "} NS_REQS" "typedef struct _TAG_TYPE" "} TAG_TYPE")
host_extract("${parser}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/base/applications/network/netsh/netsh.c"
    FUNCTIONS MatchToken FindTag MatchTagsInCmdLine PreprocessCommand)
add_executable(netsh_tags tags.c "${types}" "${parser}")
target_include_directories(netsh_tags PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME netsh.tags COMMAND netsh_tags)
