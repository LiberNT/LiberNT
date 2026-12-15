# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NDIS WDI host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

add_executable(ndis_rnr t_rnr.c)
target_include_directories(ndis_rnr PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_rnr PRIVATE -Wall -Wextra)
add_test(NAME ndis.rnr COMMAND ndis_rnr)

add_executable(ndis_poll t_poll.c)
target_include_directories(ndis_poll PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_poll PRIVATE -Wall -Wextra)
add_test(NAME ndis.poll COMMAND ndis_poll)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME ndis.wlan_scan_cache
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/wlan-scan-cache-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME tcpip.lwip_fragment_limit
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/lwip-fragment-limit-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME tcpip.shutdown_completion
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tcp-shutdown-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME tcpip.ip_reassembly
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ip-reassembly-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.netcx_start
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/netcx-start-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.netcx_fragment
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/netcx-fragment-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.dma_vector
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dma-vector-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.name_lookup
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-name-lookup-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    foreach(NDIS_NAME_CASE lwm_path im_name)
        add_test(NAME ndis.adapter_name.${NDIS_NAME_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-adapter-name-test.py
                --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${NDIS_NAME_CASE})
    endforeach()
    foreach(NDIS_REGISTRY_CASE export_name add_device)
        add_test(NAME ndis.registry_type.${NDIS_REGISTRY_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-registry-type-test.py
                --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${NDIS_REGISTRY_CASE})
    endforeach()
    add_test(NAME ndis.global_bind
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-global-bind-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.protocol_walk
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-protocol-walk-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.pended_bind
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-pended-bind-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.bind_registry_path
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ndis-bind-registry-path-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME iphlpapi.echo_buffer
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/echo-buffer-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.pi_network_packaging
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/pi-network-packaging-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
    foreach(ARP_CASE ethernet short_hardware long_hardware no_hardware short_protocol long_protocol both_short)
        add_test(NAME tcpip.arp_length.${ARP_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/arp-length-test.py
                --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${ARP_CASE})
    endforeach()
    add_test(NAME ndis.genet_init
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/genet-init-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.genet_firmware
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/genet-firmware-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME tcpip.echo_reply
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/echo-reply-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    foreach(driver nvnet vmxnet3)
        add_test(NAME ndis.${driver}_rx_burst
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/rx-burst-test.py
                --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} ${driver})
    endforeach()
    foreach(ACCEPT_CASE new_socket event file_of_another_driver listening_socket afd_helper kernel_handle
                        no_data_access closed_handle bound_socket datagram_socket accept_ex_socket)
        add_test(NAME afd.accept.${ACCEPT_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/afd-accept-test.py
                --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${ACCEPT_CASE})
    endforeach()
    add_test(NAME afd.listen_complete
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/afd-listen-complete-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME tcpip.echo_request
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/echo-request-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME ndis.e1000_interrupt_rearm
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/e1000-interrupt-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()

add_executable(afd_sendwindow afd/sendwindow-test.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/afd/afd/sendwindow.c)
target_include_directories(afd_sendwindow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/afd)
target_compile_options(afd_sendwindow PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.send_window_lifetime COMMAND afd_sendwindow)

add_executable(tcpip_udpqueue t_udpqueue.c)
target_include_directories(tcpip_udpqueue PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/tcpip/include)
add_test(NAME tcpip.udp_receive_queue COMMAND tcpip_udpqueue)

if(Python3_Interpreter_FOUND)
    add_test(NAME tcpip.interface_core_lock
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tcpip-interface-lock-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
