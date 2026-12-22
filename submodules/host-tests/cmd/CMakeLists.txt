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

set(tool "${REACTOS_HOST_SOURCE_ROOT}/base/shell/cmd")
set(prompt "${CMAKE_CURRENT_BINARY_DIR}/prompt.h")
host_extract("${prompt}" SOURCE "${tool}/builtins.c" FUNCTIONS WCMD_ask_overwrite)
add_executable(cmd_prompt prompt.c "${prompt}")
target_include_directories(cmd_prompt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

set(local "${tool}/lang/fr-FR.rc")
set(fallback "${tool}/lang/en-US.rc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${local}" "${fallback}")
file(STRINGS "${local}" answers REGEX "^ +WCMD_(YES|NO|ALL),")
file(STRINGS "${fallback}" messages REGEX "^ +WCMD_LNT_(OVERWRITE_KEYS|OVERWRITE),")
foreach(entry IN LISTS answers messages)
    string(REGEX REPLACE "^ +([A-Z_]+), +" "\\1=L" definition "${entry}")
    target_compile_definitions(cmd_prompt PRIVATE "${definition}")
endforeach()
add_test(NAME cmd.prompt COMMAND cmd_prompt)

set(dirtest "${CMAKE_CURRENT_BINARY_DIR}/dir.h")
set(voldrv "${CMAKE_CURRENT_BINARY_DIR}/vol.h")
host_extract("${dirtest}" SOURCE "${tool}/directory.c" FUNCTIONS WCMD_directory)
host_extract("${voldrv}" SOURCE "${tool}/builtins.c" FUNCTIONS WCMD_print_volume_information)
add_executable(cmd_dir dir.c "${dirtest}" "${voldrv}")
target_include_directories(cmd_dir PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmd.dir COMMAND cmd_dir)
