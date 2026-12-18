# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Kernel security driver host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_machine_counter.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/crypto/ksecdd/random.c
    FUNCTIONS KsecReadMachineSpecificCounters)
add_executable(ksecdd_arm_machine_counter t_arm_machine_counter.c ${CMAKE_CURRENT_BINARY_DIR}/arm_machine_counter.h)
target_compile_options(ksecdd_arm_machine_counter PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter
    -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(ksecdd_arm_machine_counter PRIVATE -fsanitize=address,undefined)
target_include_directories(ksecdd_arm_machine_counter PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ksecdd.arm_machine_counter COMMAND ksecdd_arm_machine_counter)
