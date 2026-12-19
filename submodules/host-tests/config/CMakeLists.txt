# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Configuration manager host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(CONFIG_HOST_PYTHON3 NAMES python3 python)

if(CONFIG_HOST_PYTHON3)
    set(CONSTRUCT_NAME_EXTRACTED ${CMAKE_CURRENT_BINARY_DIR}/construct_name_extracted.inc)
    add_custom_command(
        OUTPUT ${CONSTRUCT_NAME_EXTRACTED}
        COMMAND ${CONFIG_HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/extract_construct_name.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmkeycache.c
                ${CONSTRUCT_NAME_EXTRACTED}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extract_construct_name.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmkeycache.c
        COMMENT "Extracting CmpConstructName verbatim from cmkeycache.c")

    add_executable(config_key_path_length
        t_key_path_length.c
        ${CONSTRUCT_NAME_EXTRACTED})
    target_include_directories(config_key_path_length PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_features(config_key_path_length PRIVATE c_std_99)
    target_compile_options(config_key_path_length PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(config_key_path_length PRIVATE -fsanitize=address,undefined)
    add_test(NAME config.key_path_length COMMAND config_key_path_length)
    set_tests_properties(config.key_path_length PROPERTIES TIMEOUT 20)
endif()
