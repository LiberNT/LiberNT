# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Kernel-stack reservation host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(STACK_RESERVE_PYTHON3 NAMES python3 python)

if(STACK_RESERVE_PYTHON3)
    set(STACK_RESERVE_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/kernel-stack-reserve-generated.c)
    add_custom_command(
        OUTPUT ${STACK_RESERVE_TEST_SOURCE}
        COMMAND ${STACK_RESERVE_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_kernel_stack_reserve_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/mm/nt/ntprocess.c
                ${CMAKE_CURRENT_SOURCE_DIR}/kernel_stack_reserve_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/kernel_stack_reserve_postlude.c
                ${STACK_RESERVE_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_kernel_stack_reserve_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/kernel_stack_reserve_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/kernel_stack_reserve_postlude.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/mm/nt/ntprocess.c
        COMMENT "Extracting MmGrowKernelStackEx verbatim from ntprocess.c")

    foreach(STACK_MODEL x86 amd64 arm64 ppc riscv64)
        if(STACK_MODEL STREQUAL x86)
            set(STACK_NORMAL_SIZE 0x3000)
            set(STACK_LARGE_SIZE 0xF000)
        elseif(STACK_MODEL STREQUAL amd64)
            set(STACK_NORMAL_SIZE 0x6000)
            set(STACK_LARGE_SIZE 0x12000)
        elseif(STACK_MODEL STREQUAL arm64)
            set(STACK_NORMAL_SIZE 0x8000)
            set(STACK_LARGE_SIZE 0x12000)
        elseif(STACK_MODEL STREQUAL ppc)
            set(STACK_NORMAL_SIZE 0x6000)
            set(STACK_LARGE_SIZE 0xF000)
        else()
            set(STACK_NORMAL_SIZE 0xC000)
            set(STACK_LARGE_SIZE 0x18000)
        endif()

        add_executable(mm_kernel_stack_reserve_${STACK_MODEL} ${STACK_RESERVE_TEST_SOURCE})
        target_compile_features(mm_kernel_stack_reserve_${STACK_MODEL} PRIVATE c_std_99)
        target_compile_definitions(mm_kernel_stack_reserve_${STACK_MODEL} PRIVATE
            TEST_KERNEL_STACK_SIZE=${STACK_NORMAL_SIZE}
            TEST_KERNEL_LARGE_STACK_SIZE=${STACK_LARGE_SIZE})
        target_compile_options(mm_kernel_stack_reserve_${STACK_MODEL} PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
            -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(mm_kernel_stack_reserve_${STACK_MODEL} PRIVATE -fsanitize=address,undefined)
        add_test(NAME mm.kernel_stack_reserve.${STACK_MODEL} COMMAND mm_kernel_stack_reserve_${STACK_MODEL})
        set_tests_properties(mm.kernel_stack_reserve.${STACK_MODEL} PROPERTIES TIMEOUT 20)
    endforeach()
endif()
