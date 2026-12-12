# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     IP helper host tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

function(iphlpapi_function_test name path begin end)
    set(source "${REACTOS_HOST_SOURCE_ROOT}/${path}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" implementation)
    string(FIND "${implementation}" "${begin}" first)
    string(FIND "${implementation}" "${end}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot locate ${name} in ${source}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${implementation}" ${first} ${length} implementation)
    configure_file(${name}.c.in ${name}.c @ONLY)
    add_executable(iphlpapi_${name} "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
    target_compile_options(iphlpapi_${name} PRIVATE -Wall -Wextra -Wno-unused-function -Wno-sign-compare)
    add_test(NAME iphlpapi.${name} COMMAND iphlpapi_${name})
endfunction()

iphlpapi_function_test(interface_snapshot dll/win32/iphlpapi/ifenum_reactos.c
                       "typedef struct _INTERFACE_SNAPSHOT" "InterfaceIndexTable *getInterfaceIndexTable(void) {")
iphlpapi_function_test(interface_set dll/win32/iphlpapi/ifenum_reactos.c
                       "static NTSTATUS getInterfaceInfoSet(" "typedef struct _INTERFACE_SNAPSHOT")

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME iphlpapi.route_table COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/route-table-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
