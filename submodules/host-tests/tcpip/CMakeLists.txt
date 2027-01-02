# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Tests of the TCP/IP driver
# COPYRIGHT:   Copyright 2026 LiberNT

set(tcpip "${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tcpip")
set(core "${tcpip}/lwip/src/core")
set(inet "${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/inet")
set(LWIP_CORE "${core}/tcp.c" "${core}/tcp_out.c" "${core}/pbuf.c" "${core}/mem.c" "${core}/memp.c" "${core}/inet_chksum.c"
    "${core}/def.c" "${core}/stats.c" "${core}/ipv4/ip4_addr.c"
    "${inet}/mptcp.c" "${inet}/mptcp_tcp.c" "${inet}/mptcp_paths.c" "${inet}/mptcp_wire.c")
set(wire ${LWIP_CORE} "${core}/tcp_in.c" "${tcpip}/ip/stream/initial-rto.c")
set(join_wire ${wire})
list(REMOVE_ITEM join_wire "${core}/tcp_out.c")

host_c_test(NAME tcpip.initial_rto SOURCE initial-rto.c COMPONENT ip SOURCES ${wire})

host_c_test(NAME tcpip.loopback_ack SOURCE loopback-ack.c COMPONENT ip SOURCES ${wire})

host_c_test(NAME tcpip.join_wire SOURCE join-wire.c COMPONENT ip SOURCES ${join_wire})

host_c_test(NAME tcpip.connect_refused SOURCE connect-refused.c COMPONENT ip SOURCES ${wire})

host_c_test(NAME tcpip.timers SOURCE t_timers.c COMPONENT ip SOURCES "${core}/mem.c" "${core}/memp.c" "${core}/def.c")

set(routes ipv4/route-fixture.c "${tcpip}/ip/ipv4/route.c" "${tcpip}/ip/ipv4/source.c")
set(sums "${tcpip}/ip/ipv4/checksum.c" "${tcpip}/tcpip/chksum.c" "${core}/inet_chksum.c" "${core}/def.c")
host_c_test(NAME tcpip.path SOURCE ipv4/path.c COMPONENT ip SOURCES ${routes} "${core}/def.c")

host_c_test(NAME tcpip.route SOURCE ipv4/route.c COMPONENT ip SOURCES ${routes})

host_c_test(NAME tcpip.route_create SOURCE route-create.c COMPONENT ip SOURCES ${routes})

host_c_test(NAME tcpip.loopback_destination SOURCE loopback-destination.c COMPONENT ip)

host_c_test(NAME tcpip.connect_timeout SOURCE connect-timeout.c COMPONENT ip)

host_c_test(NAME tcpip.packet SOURCE ipv4/packet.c COMPONENT ip SOURCES "${tcpip}/ip/packet.c"
    "${tcpip}/ip/ipv4/fragment.c" "${tcpip}/ip/ipv4/input.c" "${tcpip}/ip/ipv4/output.c" ${sums})

host_c_test(NAME tcpip.echo SOURCE ipv4/echo.c COMPONENT ip SOURCES "${tcpip}/ip/packet.c" "${tcpip}/ip/ipv4/input.c"
    "${tcpip}/ip/ipv4/destination.c" "${tcpip}/ip/ipv4/icmp.c" "${tcpip}/ip/ipv4/output.c" ${routes} ${sums})

host_c_test(NAME tcpip.neighbor SOURCE ipv4/neighbor.c COMPONENT ip SOURCES "${tcpip}/ip/packet.c"
    "${tcpip}/ip/ipv4/neighbor.c" "${tcpip}/ip/ipv4/arp.c")

host_c_test(NAME tcpip.pool SOURCE pool/test.c COMPONENT ip)

host_c_test(NAME tcpip.input_worker SOURCE t_input_worker.c COMPONENT ip)
host_c_test(NAME tcpip.input_append SOURCE t_input_append.c COMPONENT ip)

host_c_test(NAME tcpip.requests SOURCE stream/cancellation.c COMPONENT ip)

host_c_test(NAME tcpip.injection SOURCE stream/injection.c COMPONENT ip)

host_c_test(NAME tcpip.ports SOURCE ipv4/ports.c COMPONENT ip)

host_c_test(NAME tcpip.control SOURCE ipv4/control.c COMPONENT ip)

host_c_test(NAME tcpip.handoff SOURCE handoff.c COMPONENT ip)

host_c_test(NAME tcpip.buffers SOURCE buffers.c COMPONENT ip)

host_c_test(NAME tcpip.lifecycle SOURCE lifecycle.c COMPONENT tcpip)
host_c_test(NAME tcpip.all_hosts_multicast SOURCE t_all_hosts_multicast.c COMPONENT tcpip)

find_package(OpenSSL QUIET COMPONENTS Crypto)
if(OpenSSL_FOUND)
    add_library(tcpip_digest STATIC digest.c)
    target_include_directories(tcpip_digest PRIVATE "${inet}")
    target_link_libraries(tcpip_digest PRIVATE OpenSSL::Crypto)

    host_c_test(NAME tcpip.primary SOURCE primary.c COMPONENT ip SOURCES ${wire} LIBS tcpip_digest OpenSSL::Crypto)

    add_executable(tcpip_mptcp mptcp.c "${inet}/mptcp.c")
    target_include_directories(tcpip_mptcp PRIVATE "${inet}")
    target_link_libraries(tcpip_mptcp PRIVATE tcpip_digest OpenSSL::Crypto)
    target_compile_features(tcpip_mptcp PRIVATE c_std_11)
    add_test(NAME tcpip.mptcp COMMAND tcpip_mptcp)
endif()

foreach(test held_receive held_send input_drop bulk_transfer)
    string(REPLACE "_" "-" source ${test})
    set(extra "")
    set(defines "")
    if(test STREQUAL input_drop)
        set(extra "${core}/tcp_in.c")
        set(defines REAL_TCP_INPUT=1)
    endif()
    host_c_test(NAME tcpip.${test} SOURCE ${source}.c COMPONENT ip SOURCES ${LWIP_CORE} ${extra} DEFINES ${defines}
        OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/wfp-malloc.h" -fsanitize=address,undefined -fno-omit-frame-pointer
        LIBS -fsanitize=address,undefined)
endforeach()

host_c_test(NAME tcpip.octets SOURCE t_octets.c COMPONENT ip)
host_c_test(NAME tcpip.entity_list SOURCE t_entity_list.c COMPONENT tcpip DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME tcpip.core_lock SOURCE t_core_lock.c COMPONENT ip)
