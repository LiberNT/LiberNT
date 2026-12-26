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
host_extract("${timeout}.wfp" SOURCE "${tcpip}/ip/lwip_glue/wfpreceive.c" FUNCTIONS LibTCPWfpEndConnection)
file(GENERATE OUTPUT "${timeout}" CONTENT "#include \"connect-timeout.h.tcp\"\n#include \"connect-timeout.h.event\"\n#include \"connect-timeout.h.wfp\"\n#include \"connect-timeout.h.glue\"\n")
add_executable(tcpip_connect_timeout connect-timeout.c "${timeout}.tcp" "${timeout}.event" "${timeout}.wfp" "${timeout}.glue")
target_include_directories(tcpip_connect_timeout PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_connect_timeout PRIVATE NO_SYS=1 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0)
target_compile_features(tcpip_connect_timeout PRIVATE c_std_11)
add_test(NAME tcpip.connect_timeout COMMAND tcpip_connect_timeout)

set(glue "${CMAKE_CURRENT_BINARY_DIR}/wfp-glue-code.h")
host_extract("${glue}.receive" SOURCE "${tcpip}/ip/lwip_glue/wfpreceive.c"
    FUNCTIONS LibTCPWfpQueueReceive LibTCPWfpDetachEnded LibTCPWfpHoldReceiveFin LibTCPWfpEndConnection)
host_extract("${glue}.send" SOURCE "${tcpip}/ip/lwip_glue/wfpsend.c"
    FUNCTIONS LibTCPWfpEndSend LibTCPWfpLinger LibTCPPollSend LibTCPRetrySend)
host_extract("${glue}.tcp" SOURCE "${tcpip}/ip/lwip_glue/tcp.c"
    BLOCKS "typedef struct _TCP_WFP_INJECTION" "} TCP_WFP_INJECTION"
    FUNCTIONS LibTCPEmptyQueue LibTCPEnqueuePacket LibTCPRecvedChunked LibTCPRecvedDrainCredit LibTCPWfpActionStatus LibTCPWfpReceive
              LibTCPWfpCompleteInjection LibTCPWfpFlushInjections LibTCPAbortConnection LibTCPReceiveFin
              LibTCPWfpFinishSendDisconnect LibTCPWfpDrainInjections LibTCPWfpInjectReceive LibTCPWfpInjectCallback LibTCPWfpInjectStream
              InternalSendEventHandler InternalRecvEventHandler InternalErrorEventHandler LibTCPShutdownCallback LibTCPCloseCallback LibTCPSendCallback)
file(GENERATE OUTPUT "${glue}" CONTENT
    "#include \"wfp-glue-code.h.receive\"\n#include \"wfp-glue-code.h.send\"\n#include \"wfp-glue-code.h.tcp\"\n")
foreach(test held_receive held_send input_drop)
    string(REPLACE "_" "-" source ${test})
    add_executable(tcpip_${test} ${source}.c "${glue}.receive" "${glue}.send" "${glue}.tcp"
        "${core}/tcp.c" "${core}/tcp_out.c" "${core}/pbuf.c" "${core}/mem.c"
        "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
    target_include_directories(tcpip_${test} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
    target_compile_definitions(tcpip_${test} PRIVATE
        __LIBERNT__=1 NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
        MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0
        LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS LWIP_HOOK_FILENAME="test-hooks.h")
    target_compile_features(tcpip_${test} PRIVATE c_std_11)
    target_compile_options(tcpip_${test} PRIVATE -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(tcpip_${test} PRIVATE -fsanitize=address,undefined -Wl,--wrap=malloc)
    add_test(NAME tcpip.${test} COMMAND tcpip_${test})
endforeach()
target_sources(tcpip_input_drop PRIVATE "${core}/tcp_in.c")
target_compile_definitions(tcpip_input_drop PRIVATE
    REAL_TCP_INPUT=1 CHECKSUM_CHECK_TCP=0 LWIP_WND_SCALE=1 TCP_RCV_SCALE=4 "TCP_WND=(512*1024)")

set(route "${CMAKE_CURRENT_BINARY_DIR}/route-create.h")
host_extract("${route}.router" SOURCE "${tcpip}/ip/network/router.c" FUNCTIONS RouterCreateRoute)
host_extract("${route}.info" SOURCE "${tcpip}/tcpip/ninfo.c" FUNCTIONS InfoTdiSetRoute)
file(GENERATE OUTPUT "${route}" CONTENT "#include \"route-create.h.router\"\n#include \"route-create.h.info\"\n")
add_executable(tcpip_route_create route-create.c "${route}.router" "${route}.info")
target_include_directories(tcpip_route_create PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(tcpip_route_create PRIVATE c_std_11)
add_test(NAME tcpip.route_create COMMAND tcpip_route_create)

set(destination "${CMAKE_CURRENT_BINARY_DIR}/loopback-destination.h")
host_extract("${destination}" SOURCE "${tcpip}/ip/network/interface.c" FUNCTIONS IPv4AcceptDestination)
add_executable(tcpip_loopback_destination loopback-destination.c "${destination}")
target_include_directories(tcpip_loopback_destination PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(tcpip_loopback_destination PRIVATE c_std_11)
add_test(NAME tcpip.loopback_destination COMMAND tcpip_loopback_destination)
set(stats "${CMAKE_CURRENT_BINARY_DIR}/interface-stats.h")
host_extract("${stats}" SOURCE "${tcpip}/include/ip.h"
    BLOCKS "typedef struct _SEND_RECV_STATS" "} SEND_RECV_STATS")
add_executable(tcpip_octets octets.c "${stats}")
target_include_directories(tcpip_octets PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME tcpip.octets COMMAND tcpip_octets)
