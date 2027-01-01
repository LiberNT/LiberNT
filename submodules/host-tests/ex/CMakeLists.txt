# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Executive host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(EX_HOST_PYTHON3 NAMES python3 python)

if(EX_HOST_PYTHON3)
    set(SESSION_PROCESS_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/session_process_extracted.inc)
    add_custom_command(
        OUTPUT ${SESSION_PROCESS_EXTRACTED}
        COMMAND ${EX_HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_session_process.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/ex/exsysproc.c
                ${SESSION_PROCESS_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_session_process.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/ex/exsysproc.c
        COMMENT "Extracting ExpQuerySessionProcessInformation verbatim from exsysproc.c")

    add_executable(ex_session_process_probe
        t_session_process_probe.c
        ${SESSION_PROCESS_EXTRACTED})
    target_include_directories(ex_session_process_probe PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(ex_session_process_probe PRIVATE c_std_99)
    target_compile_options(ex_session_process_probe PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ex_session_process_probe PRIVATE -fsanitize=address,undefined)
    add_test(NAME ex.session_process_probe COMMAND ex_session_process_probe)
    set_tests_properties(ex.session_process_probe PROPERTIES TIMEOUT 20)
endif()
