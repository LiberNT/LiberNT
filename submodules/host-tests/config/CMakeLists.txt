# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the registry key fixtures
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME config.app_hive_close SOURCE t_app_hive_close.c COMPONENT ntoskrnl)
host_c_test(NAME config.hive_flush_hard_errors SOURCE t_hive_flush_hard_errors.c COMPONENT ntoskrnl)

if(HOST_TEST_MKHIVE AND NOT CMAKE_HOST_WIN32)
set(keyapi "${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeyapi.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${keyapi}")
file(READ "${keyapi}" source)
string(FIND "${source}" "NTSTATUS\nNTAPI\nCmRenameKey(" start)
if(start LESS 0)
    message(FATAL_ERROR "Cannot find CmRenameKey in ${keyapi}")
endif()
string(SUBSTRING "${source}" ${start} -1 source)
string(FIND "${source}" "\n}\n" end)
if(end LESS 0)
    message(FATAL_ERROR "Cannot find the end of CmRenameKey in ${keyapi}")
endif()
math(EXPR end "${end} + 3")
string(SUBSTRING "${source}" 0 ${end} source)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cmrenamekey.inc" "${source}")

set(CMLIB ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib)
set(MKHIVE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/tools/mkhive)
add_executable(config_rename_key t_rename_key.c ${MKHIVE}/rtl.c)
target_compile_definitions(config_rename_key PRIVATE
    CMLIB_HOST MKHIVE_HOST NASSERT NTDDI_VERSION=0x0A000010 TARGET_amd64 _NTSYSTEM_ __NO_CTYPE_INLINES __LIBERNT__)
target_include_directories(config_rename_key PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR} ${CMLIB} ${MKHIVE} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/host ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/inflib)
target_compile_options(config_rename_key PRIVATE -g -std=gnu99 -fshort-wchar -Wno-multichar -w)
target_link_libraries(config_rename_key PRIVATE mkhive_cmlib mkhive_unicode)
add_test(NAME config.rename_key COMMAND config_rename_key)

file(GLOB CONFIG_CMLIB_SOURCES CONFIGURE_DEPENDS ${CMLIB}/*.c)
add_library(config_cmlib STATIC ${CONFIG_CMLIB_SOURCES} ${MKHIVE}/rtl.c)
target_compile_definitions(config_cmlib PUBLIC
    CMLIB_HOST MKHIVE_HOST NASSERT NTDDI_VERSION=0x0A000010 TARGET_amd64 _NTSYSTEM_ __NO_CTYPE_INLINES __LIBERNT__)
target_include_directories(config_cmlib PUBLIC
    ${CMLIB} ${MKHIVE} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/host ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/inflib)
target_compile_options(config_cmlib PUBLIC
    -g -O1 -std=gnu99 -fshort-wchar -fno-builtin-wcslen -Wno-multichar -w -fsanitize=address -fno-omit-frame-pointer)
target_link_options(config_cmlib PUBLIC -fsanitize=address)

set(bigdata "${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmbigdata.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bigdata}")
file(READ "${bigdata}" source)
string(REGEX REPLACE "#include [^\n]*\n" "" source "${source}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cmbigdata.inc" "${source}")
add_executable(config_value_cells t_value_cells.c)
target_include_directories(config_value_cells PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(config_value_cells PRIVATE config_cmlib mkhive_unicode)
add_test(NAME config.value_cells COMMAND config_value_cells)
set_tests_properties(config.value_cells PROPERTIES TIMEOUT 120 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmkeyname.inc SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeycache.c
    FUNCTIONS CmpNameCharCount CmpReadNameFromBlock CmpGetNameLength? CmpConstructName)
add_executable(config_key_name t_key_name.c ${CMAKE_CURRENT_BINARY_DIR}/cmkeyname.inc)
target_include_directories(config_key_name PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(config_key_name PRIVATE config_cmlib)
foreach(Length 100 32766 32768 65530 65532 65534 65536 65538 66000 131072 200000)
    add_test(NAME config.key_name_${Length} COMMAND config_key_name ${Length})
    set_tests_properties(config.key_name_${Length} PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
endforeach()
endif()

if(HOST_TEST_CONFIG)
find_program(CONFIG_HOST_PYTHON3 NAMES python3 python)

if(CONFIG_HOST_PYTHON3)
    set(SECURITY_CACHE_LOCK_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/security-cache-lock-generated.c)
    add_custom_command(
        OUTPUT ${SECURITY_CACHE_LOCK_TEST_SOURCE}
        COMMAND ${CONFIG_HOST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_security_cache_lock_harness.py
                ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeysecurity.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_postlude.c
                ${SECURITY_CACHE_LOCK_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_security_cache_lock_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/security_cache_postlude.c
                ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeysecurity.c
        COMMENT "Extracting the registry security-cache locking paths verbatim")

    add_executable(config_security_cache_lock ${SECURITY_CACHE_LOCK_TEST_SOURCE})
    target_compile_features(config_security_cache_lock PRIVATE c_std_99)
    target_compile_options(config_security_cache_lock PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(config_security_cache_lock PRIVATE -fsanitize=address,undefined)
    add_test(NAME config.security_cache_lock COMMAND config_security_cache_lock)
    set_tests_properties(config.security_cache_lock PROPERTIES TIMEOUT 20)
endif()
endif()
