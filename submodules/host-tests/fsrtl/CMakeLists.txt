# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     FsRtl name matcher host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(fsrtl_expression
    t_fsrtlexpr.c
    ${REACTOS_HOST_SOURCE_ROOT}/ntos/fsrtl/unicodename.c
    ${REACTOS_HOST_SOURCE_ROOT}/ntos/fsrtl/ansiname.c)
target_include_directories(fsrtl_expression PRIVATE
    include
    ${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/kmtests/ntos_fsrtl)
target_compile_features(fsrtl_expression PRIVATE c_std_11)
target_compile_options(fsrtl_expression PRIVATE -fshort-wchar -Wall -Werror -Wno-unused-function -Wno-multichar -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(fsrtl_expression PRIVATE -fsanitize=address,undefined)
add_test(NAME fsrtl_expression COMMAND fsrtl_expression)
set_tests_properties(fsrtl_expression PROPERTIES TIMEOUT 20)

host_c_test(NAME fsrtl.filter_no_pool SOURCE t_filter_no_pool.c COMPONENT ntoskrnl)

find_program(HOST_PYTHON3 NAMES python3 python)

# fsrtl_ecp_lookaside compiles FsRtlAllocateExtraCreateParameterFromLookasideList
# extracted verbatim from the production ecp.c, so the test always exercises
# the current source.
if(HOST_PYTHON3)
    set(ECPALLOC_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/ecpalloc_extracted.inc)
    add_custom_command(
        OUTPUT ${ECPALLOC_EXTRACTED}
        COMMAND ${HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_ecpalloc.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/fsrtl/ecp.c
                ${ECPALLOC_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_ecpalloc.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/fsrtl/ecp.c
        COMMENT "Extracting FsRtlAllocateExtraCreateParameterFromLookasideList verbatim from ecp.c")

    add_executable(fsrtl_ecp_lookaside
        t_ecp_lookaside.c
        ${ECPALLOC_EXTRACTED})
    target_include_directories(fsrtl_ecp_lookaside PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(fsrtl_ecp_lookaside PRIVATE c_std_11)
    target_compile_options(fsrtl_ecp_lookaside PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(fsrtl_ecp_lookaside PRIVATE -fsanitize=address,undefined)
    add_test(NAME fsrtl_ecp_lookaside COMMAND fsrtl_ecp_lookaside)
    set_tests_properties(fsrtl_ecp_lookaside PROPERTIES TIMEOUT 20)
endif()
