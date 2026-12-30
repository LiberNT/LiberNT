# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Direct map cache change regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(DIRECT_CACHE_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/directcache-generated.c)
add_custom_command(OUTPUT ${DIRECT_CACHE_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DNTINIT_SOURCE=${MMCC_KERNEL_ROOT}/mm/nt/ntinit.c
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/directcache-fixture.c.in
            -DOUTPUT=${DIRECT_CACHE_SOURCE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/make-directcache.cmake
    DEPENDS ${MMCC_KERNEL_ROOT}/mm/nt/ntinit.c ${CMAKE_CURRENT_SOURCE_DIR}/directcache-fixture.c.in
            ${CMAKE_CURRENT_SOURCE_DIR}/make-directcache.cmake
    VERBATIM)
add_executable(mm_directcache ${DIRECT_CACHE_SOURCE})
add_test(NAME mm.directcache COMMAND mm_directcache)
