# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     ws2help writer-wakeup host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT Project

add_executable(ws2help_writerwake
    t_writerwake.c)
target_include_directories(ws2help_writerwake PRIVATE
    include
    ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/ws2help
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/winsock)
target_compile_features(ws2help_writerwake PRIVATE c_std_11)
target_compile_options(ws2help_writerwake PRIVATE -Wall -Werror -Wno-unused-function -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ws2help_writerwake PRIVATE -fsanitize=address,undefined)
target_link_libraries(ws2help_writerwake PRIVATE pthread)
add_test(NAME ws2help_writerwake COMMAND ws2help_writerwake)
set_tests_properties(ws2help_writerwake PROPERTIES TIMEOUT 60)

# comparison baseline: the same harness over the pre-PR pulse implementation,
# asserting the lost-wakeup defect the PR removes
add_executable(ws2help_pulsewake t_writerwake.c)
target_compile_definitions(ws2help_pulsewake PRIVATE WSH_TEST_PULSE_REFERENCE)
target_include_directories(ws2help_pulsewake PRIVATE
    include
    ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/ws2help
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/winsock)
target_compile_features(ws2help_pulsewake PRIVATE c_std_11)
target_compile_options(ws2help_pulsewake PRIVATE -Wall -Werror -Wno-unused-function -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ws2help_pulsewake PRIVATE -fsanitize=address,undefined)
target_link_libraries(ws2help_pulsewake PRIVATE pthread)
add_test(NAME ws2help_pulsewake COMMAND ws2help_pulsewake)
set_tests_properties(ws2help_pulsewake PROPERTIES TIMEOUT 60)
