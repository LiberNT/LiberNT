# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Build the MmCopyMemory regression test
# COPYRIGHT:   Copyright 2026 LiberNT

set(COPY_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/copymemory-generated.c)
set(FAULT_SOURCE ${MMCC_KERNEL_ROOT}/mm/nt/ntfault.c)
add_custom_command(OUTPUT ${COPY_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${FAULT_SOURCE} -DOUTPUT=${COPY_SOURCE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/make-copymemory.cmake
    DEPENDS ${FAULT_SOURCE} ${CMAKE_CURRENT_SOURCE_DIR}/copymemory-fixture.c.in
            ${CMAKE_CURRENT_SOURCE_DIR}/make-copymemory.cmake
    VERBATIM)
add_executable(mm_copymemory ${COPY_SOURCE})
add_test(NAME mm.copymemory COMMAND mm_copymemory)
