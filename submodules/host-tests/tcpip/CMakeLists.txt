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
