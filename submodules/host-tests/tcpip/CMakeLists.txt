# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Drive the TCP handshake timer without a network or a system clock
# COPYRIGHT:   Copyright 2026 LiberNT

set(tcpip "${REACTOS_HOST_SOURCE_ROOT}/drivers/network/tcpip")
set(core "${tcpip}/lwip/src/core")
set(hook "${CMAKE_CURRENT_BINARY_DIR}/initial-rto.h")
host_extract("${hook}" SOURCE "${tcpip}/ip/lwip_glue/tcp.c" FUNCTIONS LibTCPInitialRto)

set(options "${tcpip}/include/lwip/lwipopts.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${options}")
file(STRINGS "${options}" timers REGEX "^#define (ETH_PAD_SIZE |MEM_ALIGNMENT |TCP_MSS |TCP_TMR_INTERVAL |TCP_MAXRTX |TCP_SYNMAXRTX |LWIP_HOOK_TCP_INITIAL_RTO\\()")
string(REPLACE ";" "\n" timers "${timers}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lwipopts.h" CONTENT "${timers}\n")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/arch/cc.h" CONTENT "")

add_executable(tcpip_initial_rto initial-rto.c "${hook}"
    "${core}/tcp.c" "${core}/tcp_out.c" "${core}/pbuf.c" "${core}/mem.c"
    "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
target_include_directories(tcpip_initial_rto PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_initial_rto PRIVATE
    NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
    MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0
    LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS LWIP_HOOK_FILENAME="test-hooks.h")
target_compile_features(tcpip_initial_rto PRIVATE c_std_11)
add_test(NAME tcpip.initial_rto COMMAND tcpip_initial_rto)

set(timeout "${CMAKE_CURRENT_BINARY_DIR}/connect-timeout.h")
host_extract("${timeout}.tcp" SOURCE "${tcpip}/ip/transport/tcp/tcp.c" FUNCTIONS TCPTranslateError)
host_extract("${timeout}.event" SOURCE "${tcpip}/ip/transport/tcp/event.c" FUNCTIONS TCPFinEventHandler TCPConnectEventHandler)
host_extract("${timeout}.glue" SOURCE "${tcpip}/ip/lwip_glue/tcp.c" FUNCTIONS InternalErrorEventHandler)
file(GENERATE OUTPUT "${timeout}" CONTENT "#include \"connect-timeout.h.tcp\"\n#include \"connect-timeout.h.event\"\n#include \"connect-timeout.h.glue\"\n")
add_executable(tcpip_connect_timeout connect-timeout.c "${timeout}.tcp" "${timeout}.event" "${timeout}.glue")
target_include_directories(tcpip_connect_timeout PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_connect_timeout PRIVATE NO_SYS=1 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0)
target_compile_features(tcpip_connect_timeout PRIVATE c_std_11)
add_test(NAME tcpip.connect_timeout COMMAND tcpip_connect_timeout)

set(destination "${CMAKE_CURRENT_BINARY_DIR}/loopback-destination.h")
host_extract("${destination}" SOURCE "${tcpip}/ip/network/interface.c" FUNCTIONS IPv4AcceptDestination)
add_executable(tcpip_loopback_destination loopback-destination.c "${destination}")
target_include_directories(tcpip_loopback_destination PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(tcpip_loopback_destination PRIVATE c_std_11)
add_test(NAME tcpip.loopback_destination COMMAND tcpip_loopback_destination)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/nldef.h" CONTENT "")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/tcpip_undoc.h" CONTENT "")
set(source "${CMAKE_CURRENT_BINARY_DIR}/ipv4/source.h")
host_extract("${source}" SOURCE "${tcpip}/ip/network/interface.c" FUNCTIONS NteFindAddress NteMatchLength IPLocateUnicastInterface GetInterfaceSourceAddress)
add_library(tcpip_route_common OBJECT ipv4/route-fixture.c "${tcpip}/ip/ipv4/route.c" "${source}")
target_include_directories(tcpip_route_common PUBLIC ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_route_common PUBLIC c_std_11)

add_executable(tcpip_route ipv4/route.c)
target_link_libraries(tcpip_route PRIVATE tcpip_route_common)
add_test(NAME tcpip.route COMMAND tcpip_route)

set(route "${CMAKE_CURRENT_BINARY_DIR}/ipv4/route-create.h")
host_extract("${route}" SOURCE "${tcpip}/tcpip/ninfo.c" FUNCTIONS InfoTdiSetRoute)
add_executable(tcpip_route_create route-create.c "${route}")
target_link_libraries(tcpip_route_create PRIVATE tcpip_route_common)
add_test(NAME tcpip.route_create COMMAND tcpip_route_create)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/icmp.h" CONTENT "")
add_executable(tcpip_packet ipv4/packet.c "${tcpip}/ip/ipv4/fragment.c"
    "${tcpip}/ip/ipv4/input.c" "${tcpip}/ip/ipv4/output.c")
target_include_directories(tcpip_packet PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_packet PRIVATE c_std_11)
add_test(NAME tcpip.packet COMMAND tcpip_packet)

add_executable(tcpip_neighbor ipv4/neighbor.c "${tcpip}/ip/ipv4/neighbor.c" "${tcpip}/ip/ipv4/arp.c")
target_include_directories(tcpip_neighbor PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_neighbor PRIVATE c_std_11)
add_test(NAME tcpip.neighbor COMMAND tcpip_neighbor)

set(control "${CMAKE_CURRENT_BINARY_DIR}/ipv4/udp-control.h")
host_extract("${control}" SOURCE "${tcpip}/ip/transport/udp/udp.c" FUNCTIONS UDPReadControlInt UDPParseSendControl UDPIsLoopbackAddress UDPRoutePktInfoOnInterface UDPRoutePktInfo)
add_executable(tcpip_control ipv4/control.c "${control}")
target_include_directories(tcpip_control PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_control PRIVATE c_std_11)
add_test(NAME tcpip.control COMMAND tcpip_control)

set(inet "${REACTOS_HOST_SOURCE_ROOT}/drivers/network/inet")
foreach(header precomp.h ntifs.h ndk/exfuncs.h wdmsec.h)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/driver/${header}" CONTENT "")
endforeach()
add_executable(tcpip_lifecycle lifecycle.c)
target_include_directories(tcpip_lifecycle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/driver" "${inet}")
target_compile_features(tcpip_lifecycle PRIVATE c_std_11)
add_test(NAME tcpip.lifecycle COMMAND tcpip_lifecycle)

find_package(OpenSSL QUIET COMPONENTS Crypto)
if(OpenSSL_FOUND)
    add_executable(tcpip_mptcp mptcp.c "${inet}/mptcp.c")
    target_include_directories(tcpip_mptcp PRIVATE "${inet}")
    target_link_libraries(tcpip_mptcp PRIVATE OpenSSL::Crypto)
    target_compile_features(tcpip_mptcp PRIVATE c_std_11)
    add_test(NAME tcpip.mptcp COMMAND tcpip_mptcp)
endif()
