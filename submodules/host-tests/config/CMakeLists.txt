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
