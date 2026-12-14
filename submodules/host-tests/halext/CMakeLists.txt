# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL extension host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(HALEXT_ARMCOMMON ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/timer_select.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/halext.h
    BLOCKS "typedef struct _HAL_ARM64_TIMER" "#define HAL_ARM64_BUGCHECK_NO_TIMER")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/timer_select_code.h SOURCE ${HALEXT_ARMCOMMON}/timer.c
    FROM "#define HALP_GENERIC_TIMER_VECTOR")
add_executable(halext_timer_select t_timer_select.c ${CMAKE_CURRENT_BINARY_DIR}/timer_select.h
    ${CMAKE_CURRENT_BINARY_DIR}/timer_select_code.h)
target_compile_options(halext_timer_select PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(halext_timer_select PRIVATE -fsanitize=address,undefined)
target_include_directories(halext_timer_select PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME halext.timer_select COMMAND halext_timer_select)
