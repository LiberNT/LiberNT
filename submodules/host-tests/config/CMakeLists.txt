# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Configuration manager host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(CONFIG_HOST_PYTHON3 NAMES python3 python)

if(CONFIG_HOST_PYTHON3)
    set(SECURITY_CACHE_LOCK_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/security-cache-lock-generated.c)
    add_custom_command(
        OUTPUT ${SECURITY_CACHE_LOCK_TEST_SOURCE}
        COMMAND ${CONFIG_HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_security_cache_lock_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmkeysecurity.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_postlude.c
                ${SECURITY_CACHE_LOCK_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_security_cache_lock_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_postlude.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmkeysecurity.c
        COMMENT "Extracting the registry security-cache locking paths verbatim")

    add_executable(config_security_cache_lock ${SECURITY_CACHE_LOCK_TEST_SOURCE})
    target_compile_features(config_security_cache_lock PRIVATE c_std_99)
    target_compile_options(config_security_cache_lock PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(config_security_cache_lock PRIVATE -fsanitize=address,undefined)
    add_test(NAME config.security_cache_lock COMMAND config_security_cache_lock)
    set_tests_properties(config.security_cache_lock PROPERTIES TIMEOUT 20)
endif()
