# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A process that fails to be created leaves no address space behind
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(PROCFAIL_PYTHON3 NAMES python3 python)

if(PROCFAIL_PYTHON3)
    set(generated ${CMAKE_CURRENT_BINARY_DIR}/procfail-generated.c)
    set(process ${REACTOS_HOST_SOURCE_ROOT}/ntos/ps/psprocess.c)
    set(exit ${REACTOS_HOST_SOURCE_ROOT}/ntos/ps/psexit.c)
    add_custom_command(
        OUTPUT ${generated}
        COMMAND ${PROCFAIL_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_harness.py ${process} ${exit}
                ${CMAKE_CURRENT_SOURCE_DIR}/prelude.c ${CMAKE_CURRENT_SOURCE_DIR}/postlude.c ${generated}
        DEPENDS make_harness.py prelude.c postlude.c ${process} ${exit}
        VERBATIM)
    add_executable(ps_procfail ${generated})
    target_compile_features(ps_procfail PRIVATE c_std_11)
    target_compile_options(ps_procfail PRIVATE -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ps_procfail PRIVATE -fsanitize=address,undefined)
    add_test(NAME ps.create_failure COMMAND ps_procfail)
endif()
