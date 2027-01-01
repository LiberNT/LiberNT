# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DHCP client host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

add_executable(dhcpcsvc_retransmit t_retransmit.c
    ${LIBERNT_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/dhcp/retransmit.c)
target_include_directories(dhcpcsvc_retransmit PRIVATE
    ${LIBERNT_HOST_SOURCE_ROOT}/base/services/dhcpcsvc/include)
target_compile_options(dhcpcsvc_retransmit PRIVATE -Wall -Wextra)
add_test(NAME dhcpcsvc.retransmit COMMAND dhcpcsvc_retransmit)
add_test(NAME dhcpcsvc.route_delete COMMAND tcpip_route delete)

foreach(name IN ITEMS adapter_add adapter_link dispatch_loop gateway_renew lease_sleep)
    host_c_test(NAME dhcpcsvc.${name} SOURCE t_${name}.c COMPONENT dhcpcsvc)
endforeach()
