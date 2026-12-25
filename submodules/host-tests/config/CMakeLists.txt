# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the registry key fixtures
# COPYRIGHT:   Copyright 2026 LiberNT

set(keyapi "${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmkeyapi.c")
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

set(CMLIB ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/cmlib)
set(MKHIVE ${REACTOS_HOST_SOURCE_ROOT}/sdk/tools/mkhive)
add_executable(config_rename_key t_rename_key.c ${MKHIVE}/rtl.c)
target_compile_definitions(config_rename_key PRIVATE
    CMLIB_HOST MKHIVE_HOST NASSERT NTDDI_VERSION=0x0A000010 TARGET_amd64 _NTSYSTEM_ __NO_CTYPE_INLINES __LIBERNT__)
target_include_directories(config_rename_key PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR} ${CMLIB} ${MKHIVE} ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/host ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/inflib)
target_compile_options(config_rename_key PRIVATE -g -std=gnu99 -fshort-wchar -Wno-multichar -w)
target_link_libraries(config_rename_key PRIVATE mkhive_cmlib mkhive_unicode)
add_test(NAME config.rename_key COMMAND config_rename_key)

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
