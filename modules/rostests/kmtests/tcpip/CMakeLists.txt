
set(CMAKE_INCLUDE_CURRENT_DIR OFF)
include_directories(../include)

set(tcpip_root "${REACTOS_SOURCE_DIR}/drivers/network/tcpip")
add_library(tcpip_route_test OBJECT
    ${tcpip_root}/ip/ipv4/route.c
    ${tcpip_root}/ip/ipv4/selector.c
    ${tcpip_root}/ip/ipv4/neighbor.c
    ${tcpip_root}/../inet/socket_options.c
    ${tcpip_root}/../inet/multicast.c
    ${tcpip_root}/../inet/ethernet.c
    ${tcpip_root}/../inet/providers.c
    ${tcpip_root}/../inet/neighbors.c
    ${tcpip_root}/../inet/echo.c
    ${tcpip_root}/tcpip/echoreply.c
    echo.c
    membership.c
    options.c
    ecmp.c)
add_dependencies(tcpip_route_test xdk bugcodes)
target_compile_definitions(tcpip_route_test PRIVATE KMT_STANDALONE_DRIVER NDIS60 NDIS_LEGACY_DRIVER=1)
target_include_directories(tcpip_route_test BEFORE PRIVATE
    "${tcpip_root}/ip"
    "${tcpip_root}/lwip/src/include"
    "${tcpip_root}/include/lwip"
    "${tcpip_root}/include")

set(packet_core "${tcpip_root}/lwip/src/core")
add_library(tcpip_packet_test OBJECT
    packets/paths.c
    ${tcpip_root}/../inet/mptcp_tcp.c
    ${tcpip_root}/../inet/mptcp_paths.c
    ${packet_core}/tcp.c
    ${packet_core}/tcp_in.c
    ${packet_core}/tcp_out.c
    ${packet_core}/pbuf.c
    ${packet_core}/mem.c
    ${packet_core}/memp.c
    ${packet_core}/inet_chksum.c
    ${packet_core}/def.c)
add_dependencies(tcpip_packet_test xdk bugcodes)
target_compile_definitions(tcpip_packet_test PRIVATE KMT_STANDALONE_DRIVER)
target_include_directories(tcpip_packet_test BEFORE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/packets"
    "${tcpip_root}/../inet"
    "${tcpip_root}/lwip/src/include")

list(APPEND TCPIP_TEST_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    ${REACTOS_SOURCE_DIR}/drivers/network/inet/mptcp.c
    ${REACTOS_SOURCE_DIR}/drivers/network/inet/mptcp_cng.c
    ${REACTOS_SOURCE_DIR}/drivers/network/inet/mptcp_wire.c
    multipath.c
    cancel.c
    connect.c
    tdi.c
    TcpIp_drv.c)

add_library(tcpip_drv MODULE ${TCPIP_TEST_DRV_SOURCE})
set_module_type(tcpip_drv kernelmodedriver)
target_link_libraries(tcpip_drv tcpip_route_test tcpip_packet_test kmtest_printf ${PSEH_LIB})
target_include_directories(tcpip_drv BEFORE PRIVATE "${REACTOS_SOURCE_DIR}/drivers/network/inet")
add_importlibs(tcpip_drv ntoskrnl hal cng)
target_compile_definitions(tcpip_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(tcpip_drv ../include/kmt_test.h)
add_rostests_file(TARGET tcpip_drv)
