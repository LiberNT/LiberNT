# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the bounded command runner with controlled child outcomes
# COPYRIGHT:   Copyright 2026 LiberNT

set(runner "${CMAKE_CURRENT_BINARY_DIR}/runner.h")
host_extract("${runner}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/apitests/cmdutils/run.c"
    BLOCKS "#define TOOL_BOUND_MS" "#define TOOL_BOUND_MS"
    FUNCTIONS RunToolBounded)
add_executable(cmdutils_capture capture.c "${runner}")
target_include_directories(cmdutils_capture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmdutils.capture COMMAND cmdutils_capture)
