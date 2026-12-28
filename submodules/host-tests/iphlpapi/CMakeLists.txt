# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the IP helper route collector with a changing provider list
# COPYRIGHT:   Copyright 2026 LiberNT

set(iphlpapi "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/iphlpapi")
function(route_source file start stop variable)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${iphlpapi}/${file}")
    file(READ "${iphlpapi}/${file}" source)
    string(FIND "${source}" "${start}" first)
    string(FIND "${source}" "${stop}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot find ${start} in ${file}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${source}" ${first} ${length} block)
    set(${variable} "${block}" PARENT_SCOPE)
endfunction()

route_source(ipstats.h "typedef struct _RouteEntry" "typedef enum _CLASS_TABLE" route_types)
route_source(iphlpapi_private.h "typedef struct _IPRouteEntry" "/* No caddr_t" ip_route_type)
route_source(ipstats_reactos.c "BOOL isIpEntity(" "NTSTATUS getIpEntityForIfIndex(" entities)
file(STRINGS "${iphlpapi}/ipstats_reactos.c" count_definition REGEX "^DWORD getNumRoutes")
if(count_definition)
    route_source(ipstats_reactos.c "DWORD getNumRoutes(" "VOID HexDump(" count_routes)
endif()
route_source(ipstats_reactos.c "RouteTable *getRouteTable(" "DWORD getNumArpEntries(" routes)
configure_file(routes.c.in routes.c @ONLY)
add_executable(iphlpapi_routes "${CMAKE_CURRENT_BINARY_DIR}/routes.c")
target_include_directories(iphlpapi_routes PRIVATE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk")
add_test(NAME iphlpapi.routes COMMAND iphlpapi_routes)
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
