# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Name service provider host tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

function(mswsock_function_test name begin end)
    set(source "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/mswsock/nsplookup.c")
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
    add_executable(mswsock_${name} "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
    target_compile_options(mswsock_${name} PRIVATE -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers)
    add_test(NAME mswsock.${name} COMMAND mswsock_${name})
endfunction()

mswsock_function_test(global_ipv6 "static\nBOOL\nNSP_HasGlobalIpv6(" "static\nDNS_STATUS\nNSP_QueryAddresses(")
mswsock_function_test(local_addresses "static\nBOOL\nNSP_AddAddress(" "static\nBOOL\nNSP_HasGlobalIpv6(")
