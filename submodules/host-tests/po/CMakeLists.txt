# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Power manager tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME po.requested_power SOURCE t_requested_power.c COMPONENT ntoskrnl)

find_program(PO_RELATION_PYTHON3 NAMES python3 python)

if(PO_RELATION_PYTHON3)
    set(PO_RELATION_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/relation-generated.c)
    add_custom_command(
        OUTPUT ${PO_RELATION_TEST_SOURCE}
        COMMAND ${PO_RELATION_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_relation_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/po/pofx.c
                ${CMAKE_CURRENT_SOURCE_DIR}/relation_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/relation_main.c
                ${PO_RELATION_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_relation_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/relation_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/relation_main.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/po/pofx.c
        COMMENT "Extracting the PoFx relation lifetime functions verbatim from pofx.c")

    add_executable(po_pofx_relation_lifetime ${PO_RELATION_TEST_SOURCE})
    target_compile_features(po_pofx_relation_lifetime PRIVATE c_std_99)
    target_compile_options(po_pofx_relation_lifetime PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(po_pofx_relation_lifetime PRIVATE -fsanitize=address,undefined)
    find_package(Threads REQUIRED)
    target_link_libraries(po_pofx_relation_lifetime PRIVATE Threads::Threads)
    add_test(NAME po.pofx_relation_lifetime COMMAND po_pofx_relation_lifetime)
    set_tests_properties(po.pofx_relation_lifetime PROPERTIES TIMEOUT 20)
endif()
