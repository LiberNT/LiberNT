# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DHCP client retransmission schedule host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

add_executable(dhcpcsvc_retransmit t_retransmit.c
    ${REACTOS_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/dhcp/retransmit.c)
target_include_directories(dhcpcsvc_retransmit PRIVATE
    ${REACTOS_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/include)
target_compile_options(dhcpcsvc_retransmit PRIVATE -Wall -Wextra)
add_test(NAME dhcpcsvc.retransmit COMMAND dhcpcsvc_retransmit)

function(dhcp_route_test name path begin end)
    set(source "${REACTOS_HOST_SOURCE_ROOT}/${path}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" implementation)
    string(FIND "${implementation}" "${begin}" first)
    string(FIND "${implementation}" "${end}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot locate ${name} in ${path}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${implementation}" ${first} ${length} implementation)
    configure_file(${name}.c.in ${name}.c @ONLY)
    add_executable(dhcpcsvc_${name} "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
    add_test(NAME dhcpcsvc.${name} COMMAND dhcpcsvc_${name})
endfunction()

dhcp_route_test(gateway_renew base/services/dhcpcsvc/dhcp/dhclient.c
                "static void\npublish_default_gateway(" "void setup_adapter(")
dhcp_route_test(route_delete drivers/network/tcpip/ip/network/router.c
                "NTSTATUS RouterRemoveRoute(" "NTSTATUS RouterCreateRoute(")
dhcp_route_test(adapter_link base/services/dhcpcsvc/dhcp/adapter.c
                "VOID\nAdapterRemove(" "static VOID NETIOAPI_API_ AdapterInterfaceChanged(")
dhcp_route_test(adapter_add base/services/dhcpcsvc/dhcp/adapter.c
                "                if( PrepareAdapterForService( Adapter ) ) {"
                "            } else { FreeAdapter( Adapter ); Adapter = 0; }\n\n            if( !Adapter )")
dhcp_route_test(dispatch_loop base/services/dhcpcsvc/dhcp/dispatch.c
                "void\ndispatch(HANDLE hStopEvent)" "void\ngot_one(struct protocol *l)")

# The parts of the client that decide about a lease, together with its timers
function(dhcp_read_part result path begin end)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${REACTOS_HOST_SOURCE_ROOT}/${path}")
    file(READ "${REACTOS_HOST_SOURCE_ROOT}/${path}" text)
    string(FIND "${text}" "${begin}" first)
    string(FIND "${text}" "${end}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot locate ${begin} in ${path}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${text}" ${first} ${length} text)
    set(${result} "${${result}}${text}\n" PARENT_SCOPE)
endfunction()

set(implementation "")
dhcp_read_part(implementation base/services/dhcpcsvc/dhcp/dispatch.c
               "void\nadd_timeout(" "struct protocol *\nfind_protocol_by_adapter(")
dhcp_read_part(implementation base/services/dhcpcsvc/dhcp/dhclient.c
               "void\nstate_reboot(" "void\nstate_release(")
dhcp_read_part(implementation base/services/dhcpcsvc/dhcp/dhclient.c
               "static void\nstart_renew_attempt(" "void\nbootp(")
dhcp_read_part(implementation base/services/dhcpcsvc/dhcp/dhclient.c
               "void\nsend_request(" "void\nsend_decline(")
string(REPLACE "void\nstate_bound(" "static void\nstate_bound(" implementation "${implementation}")
configure_file(lease_sleep.c.in lease_sleep.c @ONLY)
add_executable(dhcpcsvc_lease_sleep "${CMAKE_CURRENT_BINARY_DIR}/lease_sleep.c"
    ${REACTOS_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/dhcp/retransmit.c)
target_include_directories(dhcpcsvc_lease_sleep PRIVATE
    ${REACTOS_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/include)
add_test(NAME dhcpcsvc.lease_sleep COMMAND dhcpcsvc_lease_sleep)
