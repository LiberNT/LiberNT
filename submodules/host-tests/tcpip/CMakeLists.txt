# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Drive the TCP handshake timer without a network or a system clock
# COPYRIGHT:   Copyright 2026 LiberNT

set(tcpip "${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tcpip")
set(core "${tcpip}/lwip/src/core")
set(options "${tcpip}/include/lwip/lwipopts.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${options}")
file(STRINGS "${options}" timers REGEX "^#define (ETH_PAD_SIZE |MEM_ALIGNMENT |TCP_MSS |LWIP_LOOPBACK_MTU |TCP_TMR_INTERVAL |TCP_MAXRTX |TCP_SYNMAXRTX |LWIP_HOOK_TCP_INITIAL_RTO\\()")
string(REPLACE ";" "\n" timers "${timers}")
file(STRINGS "${options}" path_data REGEX "^#define LWIP_PBUF_(CUSTOM_DATA |INIT_CUSTOM_DATA\\()")
foreach(line IN LISTS path_data)
    string(APPEND timers "\n${line}")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lwipopts.h" CONTENT "${timers}\n")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/arch/cc.h" CONTENT "")

add_executable(tcpip_initial_rto initial-rto.c "${tcpip}/ip/stream/initial-rto.c"
    "${core}/tcp.c" "${core}/tcp_out.c" "${core}/pbuf.c" "${core}/mem.c"
    "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
target_include_directories(tcpip_initial_rto PRIVATE stream
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_initial_rto PRIVATE
    NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
    MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0
    LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS LWIP_HOOK_FILENAME="test-hooks.h")
target_compile_features(tcpip_initial_rto PRIVATE c_std_11)
add_test(NAME tcpip.initial_rto COMMAND tcpip_initial_rto)

add_executable(tcpip_join_wire join-wire.c "${tcpip}/../inet/mptcp_wire.c"
    "${tcpip}/ip/stream/initial-rto.c"
    "${core}/tcp.c" "${core}/tcp_out.c" "${core}/tcp_in.c"
    "${core}/pbuf.c" "${core}/mem.c" "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
target_include_directories(tcpip_join_wire PRIVATE stream "${tcpip}/../inet"
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_join_wire PRIVATE LWIP_HOOK_FILENAME="wire-hooks.h"
    LWIP_WND_SCALE=1 TCP_RCV_SCALE=4 "TCP_WND=(512*1024)"
    NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
    MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
target_compile_features(tcpip_join_wire PRIVATE c_std_11)
add_test(NAME tcpip.join_wire COMMAND tcpip_join_wire)

add_executable(tcpip_connect_refused connect-refused.c "${tcpip}/ip/stream/initial-rto.c"
    "${core}/tcp.c" "${core}/tcp_out.c" "${core}/tcp_in.c"
    "${core}/pbuf.c" "${core}/mem.c" "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
target_include_directories(tcpip_connect_refused PRIVATE stream
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_connect_refused PRIVATE __LIBERNT__ LWIP_HOOK_FILENAME="test-hooks.h"
    NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
    MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
target_compile_features(tcpip_connect_refused PRIVATE c_std_11)
add_test(NAME tcpip.connect_refused COMMAND tcpip_connect_refused)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/nldef.h" CONTENT "")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/tcpip_undoc.h" CONTENT "")
add_library(tcpip_route_common OBJECT ipv4/route-fixture.c "${tcpip}/ip/ipv4/route.c" "${tcpip}/ip/ipv4/source.c")
target_include_directories(tcpip_route_common PUBLIC ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_route_common PUBLIC c_std_11)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/lwip_glue/lwip_glue.h" CONTENT "")
add_executable(tcpip_path ipv4/path.c "${core}/def.c")
target_include_directories(tcpip_path PRIVATE "${tcpip}/ip/network" "${tcpip}/ip/stream"
    "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_path PRIVATE NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0
    LWIP_SOCKET=0 LWIP_NETCONN=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS LWIP_TCP_PCB_BASE_MSS=1)
target_link_libraries(tcpip_path PRIVATE tcpip_route_common)
add_test(NAME tcpip.path COMMAND tcpip_path)

add_executable(tcpip_route ipv4/route.c)
target_link_libraries(tcpip_route PRIVATE tcpip_route_common)
add_test(NAME tcpip.route COMMAND tcpip_route)

add_executable(tcpip_route_create route-create.c)
target_include_directories(tcpip_route_create PRIVATE "${tcpip}/ip/ipv4")
target_link_libraries(tcpip_route_create PRIVATE tcpip_route_common)
add_test(NAME tcpip.route_create COMMAND tcpip_route_create)

add_executable(tcpip_loopback_destination loopback-destination.c)
target_include_directories(tcpip_loopback_destination PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/driver" "${tcpip}/ip/ipv4")
target_compile_features(tcpip_loopback_destination PRIVATE c_std_11)
add_test(NAME tcpip.loopback_destination COMMAND tcpip_loopback_destination)

add_executable(tcpip_connect_timeout connect-timeout.c)
target_include_directories(tcpip_connect_timeout PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/requests" "${tcpip}/ip/stream"
    "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_connect_timeout PRIVATE NO_SYS=1 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0)
target_compile_features(tcpip_connect_timeout PRIVATE c_std_11)
add_test(NAME tcpip.connect_timeout COMMAND tcpip_connect_timeout)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ipv4/icmp.h" CONTENT "")
add_executable(tcpip_packet ipv4/packet.c "${tcpip}/ip/ipv4/fragment.c"
    "${tcpip}/ip/ipv4/input.c" "${tcpip}/ip/ipv4/output.c" "${tcpip}/ip/ipv4/checksum.c"
    "${tcpip}/tcpip/chksum.c" "${core}/inet_chksum.c" "${core}/def.c")
target_compile_definitions(tcpip_packet PRIVATE NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0
    LWIP_SOCKET=0 LWIP_NETCONN=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
target_include_directories(tcpip_packet PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include"
    "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_features(tcpip_packet PRIVATE c_std_11)
add_test(NAME tcpip.packet COMMAND tcpip_packet)

add_executable(tcpip_echo ipv4/echo.c "${tcpip}/ip/ipv4/input.c" "${tcpip}/ip/ipv4/destination.c"
    "${tcpip}/ip/ipv4/icmp.c" "${tcpip}/ip/ipv4/output.c" "${tcpip}/ip/ipv4/checksum.c"
    "${tcpip}/tcpip/chksum.c" "${core}/inet_chksum.c" "${core}/def.c")
target_compile_definitions(tcpip_echo PRIVATE TCPIP_ECHO_TEST NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0
    LWIP_SOCKET=0 LWIP_NETCONN=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
target_include_directories(tcpip_echo PRIVATE ipv4 "${tcpip}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_link_libraries(tcpip_echo PRIVATE tcpip_route_common)
add_test(NAME tcpip.echo COMMAND tcpip_echo)

add_executable(tcpip_neighbor ipv4/neighbor.c "${tcpip}/ip/ipv4/neighbor.c" "${tcpip}/ip/ipv4/arp.c")
target_include_directories(tcpip_neighbor PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_neighbor PRIVATE c_std_11)
add_test(NAME tcpip.neighbor COMMAND tcpip_neighbor)

add_executable(tcpip_pool pool/test.c "${tcpip}/ip/lwip_glue/pool.c")
target_include_directories(tcpip_pool PRIVATE pool "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
target_compile_definitions(tcpip_pool PRIVATE NO_SYS=1 LWIP_IPV6=1 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
target_compile_features(tcpip_pool PRIVATE c_std_11)
add_test(NAME tcpip.pool COMMAND tcpip_pool)

set(worker "${CMAKE_CURRENT_BINARY_DIR}/tcpip-thread.h")
host_extract("${worker}" SOURCE "${core}/../api/tcpip.c" FUNCTIONS tcpip_thread)
set(append_input "${CMAKE_CURRENT_BINARY_DIR}/tcpip-append.h")
host_extract("${append_input}" SOURCE "${tcpip}/ip/lwip_glue/input.c" FUNCTIONS LibIPAppendInput)
set(dispatch_input "${CMAKE_CURRENT_BINARY_DIR}/tcpip-dispatch.h")
host_extract("${dispatch_input}" SOURCE "${core}/../api/tcpip.c" FUNCTIONS tcpip_thread_input)
add_executable(tcpip_input_batch input-batch.c "${worker}" "${append_input}" "${dispatch_input}")
target_include_directories(tcpip_input_batch PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(tcpip_input_batch PRIVATE -UNDEBUG)
add_test(NAME tcpip.input_batch COMMAND tcpip_input_batch)

foreach(header precomp.h lwip/tcpip.h lwip/priv/tcp_priv.h)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/requests/${header}" CONTENT "")
endforeach()
add_executable(tcpip_requests stream/cancellation.c)
target_include_directories(tcpip_requests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/requests" "${tcpip}/ip/stream")
target_compile_features(tcpip_requests PRIVATE c_std_11)
add_test(NAME tcpip.requests COMMAND tcpip_requests)

add_executable(tcpip_injection stream/injection.c)
target_include_directories(tcpip_injection PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/requests" "${tcpip}/ip/stream")
target_compile_features(tcpip_injection PRIVATE c_std_11)
add_test(NAME tcpip.injection COMMAND tcpip_injection)

add_executable(tcpip_ports ipv4/ports.c "${tcpip}/ip/stream/ports.c")
target_include_directories(tcpip_ports PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include")
target_compile_features(tcpip_ports PRIVATE c_std_11)
add_test(NAME tcpip.ports COMMAND tcpip_ports)

add_executable(tcpip_control ipv4/control.c)
target_include_directories(tcpip_control PRIVATE ipv4 "${CMAKE_CURRENT_BINARY_DIR}/ipv4" "${tcpip}/include" "${tcpip}/ip/datagram")
target_compile_features(tcpip_control PRIVATE c_std_11)
add_test(NAME tcpip.control COMMAND tcpip_control)

set(inet "${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/inet")
foreach(header precomp.h ntifs.h ndk/exfuncs.h wdmsec.h)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/driver/${header}" CONTENT "")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/requests/lwip/ip.h" CONTENT "")
add_executable(tcpip_handoff handoff.c)
target_include_directories(tcpip_handoff PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/requests" "${tcpip}/ip/lwip_glue")
target_compile_features(tcpip_handoff PRIVATE c_std_11)
add_test(NAME tcpip.handoff COMMAND tcpip_handoff)

add_executable(tcpip_buffers buffers.c)
target_include_directories(tcpip_buffers PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/driver" "${tcpip}/ip")
target_compile_features(tcpip_buffers PRIVATE c_std_11)
add_test(NAME tcpip.buffers COMMAND tcpip_buffers)

add_executable(tcpip_lifecycle lifecycle.c)
target_include_directories(tcpip_lifecycle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/driver" "${inet}")
target_compile_features(tcpip_lifecycle PRIVATE c_std_11)
add_test(NAME tcpip.lifecycle COMMAND tcpip_lifecycle)

find_package(OpenSSL QUIET COMPONENTS Crypto)
if(OpenSSL_FOUND)
    add_executable(tcpip_primary primary.c "${inet}/mptcp.c" "${inet}/mptcp_tcp.c" "${inet}/mptcp_paths.c" "${inet}/mptcp_wire.c"
        "${tcpip}/ip/stream/initial-rto.c"
        "${core}/tcp.c" "${core}/tcp_out.c" "${core}/tcp_in.c"
        "${core}/pbuf.c" "${core}/mem.c" "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
    target_include_directories(tcpip_primary PRIVATE stream "${inet}" "${LIBERNT_HOST_SOURCE_ROOT}/sdk/include"
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
    target_compile_definitions(tcpip_primary PRIVATE LWIP_HOOK_FILENAME="primary-hooks.h"
        LWIP_TCP_PCB_NUM_EXT_ARGS=1 LWIP_TCP_TIMESTAMPS=1 LWIP_TCP_SACK_OUT=1
        NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
        MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0 LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS)
    target_link_libraries(tcpip_primary PRIVATE OpenSSL::Crypto)
    target_compile_features(tcpip_primary PRIVATE c_std_11)
    add_test(NAME tcpip.primary COMMAND tcpip_primary)

    add_executable(tcpip_mptcp mptcp.c "${inet}/mptcp.c")
    target_include_directories(tcpip_mptcp PRIVATE "${inet}")
    target_link_libraries(tcpip_mptcp PRIVATE OpenSSL::Crypto)
    target_compile_features(tcpip_mptcp PRIVATE c_std_11)
    add_test(NAME tcpip.mptcp COMMAND tcpip_mptcp)
endif()

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/wfp/precomp.h" CONTENT "")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/wfp/lwipopts.h" CONTENT
    "${timers}\n#include <stddef.h>\nvoid *WfpTestMalloc(size_t);\n#define mem_clib_malloc WfpTestMalloc\n")
foreach(test held_receive held_send input_drop bulk_transfer)
    string(REPLACE "_" "-" source ${test})
    add_executable(tcpip_${test} ${source}.c
        "${core}/tcp.c" "${core}/tcp_out.c" "${core}/pbuf.c" "${core}/mem.c"
        "${core}/memp.c" "${core}/inet_chksum.c" "${core}/def.c")
    target_include_directories(tcpip_${test} PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/wfp" "${tcpip}/ip/stream" "${tcpip}/ip/lwip_glue"
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${tcpip}/lwip/src/include")
    target_compile_definitions(tcpip_${test} PRIVATE
        __LIBERNT__=1 NO_SYS=1 SYS_LIGHTWEIGHT_PROT=0 LWIP_TIMERS=0 LWIP_SOCKET=0 LWIP_NETCONN=0
        MEM_LIBC_MALLOC=1 MEMP_MEM_MALLOC=1 LWIP_STATS=0
        LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS LWIP_HOOK_FILENAME="test-hooks.h")
    target_compile_features(tcpip_${test} PRIVATE c_std_11)
    target_compile_options(tcpip_${test} PRIVATE -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(tcpip_${test} PRIVATE -fsanitize=address,undefined)
    add_test(NAME tcpip.${test} COMMAND tcpip_${test})
endforeach()
target_sources(tcpip_input_drop PRIVATE "${core}/tcp_in.c")
set(stream_read "${CMAKE_CURRENT_BINARY_DIR}/stream-read.h")
host_extract("${stream_read}" SOURCE "${tcpip}/ip/stream/data.c" FUNCTIONS FreeInput ReadStream)
set(input_join "${CMAKE_CURRENT_BINARY_DIR}/input-join.h")
host_extract("${input_join}" SOURCE "${tcpip}/ip/lwip_glue/input.c"
    FUNCTIONS InputTcpChecksum InputSegmentValid JoinedChecksum JoinInputSegments FinishInputSegments)
target_sources(tcpip_bulk_transfer PRIVATE "${stream_read}" "${input_join}")
target_compile_definitions(tcpip_bulk_transfer PRIVATE LWIP_WND_SCALE=1 TCP_RCV_SCALE=4
    "TCP_WND=(512*1024)" "TCP_SND_BUF=(512*1024)" LWIP_TCP_TIMESTAMPS=1)
target_compile_definitions(tcpip_input_drop PRIVATE
    REAL_TCP_INPUT=1 CHECKSUM_CHECK_TCP=0 LWIP_WND_SCALE=1 TCP_RCV_SCALE=4 "TCP_WND=(512*1024)")

set(stats "${CMAKE_CURRENT_BINARY_DIR}/interface-stats.h")
host_extract("${stats}" SOURCE "${tcpip}/include/ip.h"
    BLOCKS "typedef struct _SEND_RECV_STATS" "} SEND_RECV_STATS")
add_executable(tcpip_octets octets.c "${stats}")
target_include_directories(tcpip_octets PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME tcpip.octets COMMAND tcpip_octets)

host_c_test(NAME tcpip.entity_list SOURCE t_entity_list.c COMPONENT tcpip DEFINES _POSIX_C_SOURCE=200809L)
set(core_lock "${CMAKE_CURRENT_BINARY_DIR}/core-lock.h")
host_extract("${core_lock}" SOURCE "${tcpip}/ip/lwip_glue/corelock.c"
    FUNCTIONS LiftThread RestoreThread LibTCPInitCore LibTCPLockCore LibTCPUnlockCore LibTCPCoreHeld
    BLOCKS "#define LIFTED_INCREMENT" "static BOOLEAN CoreLifted;")
add_executable(tcpip_core_lock core-lock.c "${core_lock}")
target_include_directories(tcpip_core_lock PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../hostwdk/include")
target_compile_features(tcpip_core_lock PRIVATE c_std_11)
if(APPLE)
    target_compile_definitions(tcpip_core_lock PRIVATE _XOPEN_SOURCE=600 _DARWIN_C_SOURCE)
endif()
add_test(NAME tcpip.core_lock COMMAND tcpip_core_lock)
