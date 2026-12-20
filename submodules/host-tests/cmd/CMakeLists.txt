# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise the file command tests with controlled child lifetimes
# COPYRIGHT:   Copyright 2026 LiberNT

set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture.h")
host_extract("${fixture}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/apitests/cmd/fileops.c"
    BLOCKS "#define FILEOPS_OUTPUT_SIZE" "} CMD_RESULT, *PCMD_RESULT;"
    FUNCTIONS RunCmd SetupDirs CleanupDirs)
add_executable(cmd_fixture fixture.c "${fixture}")
target_include_directories(cmd_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmd.fixture COMMAND cmd_fixture)

set(move "${CMAKE_CURRENT_BINARY_DIR}/move.h")
host_extract("${move}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/base/shell/cmd/builtins.c"
    BLOCKS "RETURN_CODE WCMD_move(void)" "}")
add_executable(cmd_move move.c "${move}")
target_include_directories(cmd_move PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmd.move COMMAND cmd_move)
