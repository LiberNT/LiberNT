# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DNS API host tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

function(dnsapi_function_test name path begin end)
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
    add_executable(dnsapi_${name} "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
    target_compile_options(dnsapi_${name} PRIVATE -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers)
    add_test(NAME dnsapi.${name} COMMAND dnsapi_${name})
endfunction()

dnsapi_function_test(local_name dll/win32/dnsapi/query.c
                     "static\nBOOL\nAppendAddressRecord(" "DNS_STATUS\nWINAPI\nQuery_Main(")
dnsapi_function_test(local_host_name dll/win32/dnsapi/query.c
                     "static\nBOOL\nIsLocalHostName(" "static\nBOOL\nAppendAddressRecord(")

find_package(Threads REQUIRED)
dnsapi_function_test(resolver_servers dll/win32/dnsapi/resolver.c
                     "typedef struct _RESOLVER_SERVER" "static\nINT\nResolverBuildQuery(")
target_link_libraries(dnsapi_resolver_servers PRIVATE Threads::Threads)
target_compile_options(dnsapi_resolver_servers PRIVATE -Wno-unused-variable)
