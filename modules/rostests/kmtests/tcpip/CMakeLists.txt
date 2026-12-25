
include_directories(../include)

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
target_link_libraries(tcpip_drv kmtest_printf ${PSEH_LIB})
target_include_directories(tcpip_drv PRIVATE "${REACTOS_SOURCE_DIR}/drivers/network/inet")
add_importlibs(tcpip_drv ntoskrnl hal cng)
target_compile_definitions(tcpip_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(tcpip_drv ../include/kmt_test.h)
add_rostests_file(TARGET tcpip_drv)
