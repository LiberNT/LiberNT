# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NDIS WDI host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_sg_code.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/generic/dma.c
    BLOCKS "typedef struct _SCATTER_GATHER_CONTEXT" "} SCATTER_GATHER_CONTEXT"
    FUNCTIONS HalpSgStart? HalpSgRemaining? HalpSgAdvance? HalpScatterGatherAdapterControl
              HalpFindMapRegisterEntryForLogicalAddress " HalPutScatterGatherList"
              HalCalculateScatterGatherListSize HalBuildScatterGatherList)
add_executable(hal_sg t_hal_sg.c ${CMAKE_CURRENT_BINARY_DIR}/hal_sg_code.h)
target_include_directories(hal_sg PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME hal.chained_sg COMMAND hal_sg)

add_executable(ndis_rnr t_rnr.c)
target_include_directories(ndis_rnr PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_rnr PRIVATE -Wall -Wextra)
add_test(NAME ndis.rnr COMMAND ndis_rnr)

add_executable(ndis_poll t_poll.c)
target_include_directories(ndis_poll PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_poll PRIVATE -Wall -Wextra)
add_test(NAME ndis.poll COMMAND ndis_poll)

add_executable(afd_sendwindow afd/sendwindow-test.c
    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd/sendwindow.c)
target_include_directories(afd_sendwindow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/afd)
target_compile_options(afd_sendwindow PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.send_window_lifetime COMMAND afd_sendwindow)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/afd_packets.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd/transmit.c
    FUNCTIONS AfdTransmitSend AfdTransmitPacketsThread)
add_executable(afd_packets afd/packets-test.c ${CMAKE_CURRENT_BINARY_DIR}/afd_packets.h)
target_include_directories(afd_packets PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(afd_packets PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.packet_completion_bytes COMMAND afd_packets)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/afd_position.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd/transmit.c
    FUNCTIONS AfdTransmitFileData AfdTransmitPktFileData AfdTransmitPktFileIntoBuffer)
add_executable(afd_position afd/position-test.c ${CMAKE_CURRENT_BINARY_DIR}/afd_position.h)
target_include_directories(afd_position PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(afd_position PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.transmit_position COMMAND afd_position)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/packets-shutdown.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msafd/misc/stubs.c
    FUNCTIONS WSPTransmitPackets)
add_executable(afd_packets_shutdown afd/packets-shutdown-test.c ${CMAKE_CURRENT_BINARY_DIR}/packets-shutdown.h)
target_include_directories(afd_packets_shutdown PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(afd_packets_shutdown PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.packet_disconnect_status COMMAND afd_packets_shutdown)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/fast-send.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd/main.c
    FUNCTIONS AfdFastIoDeviceControl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/fast-write.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd/write.c
    FUNCTIONS AfdFastConnectedSocketWriteData)
add_executable(afd_fast_send afd/fast-send-test.c ${CMAKE_CURRENT_BINARY_DIR}/fast-send.h ${CMAKE_CURRENT_BINARY_DIR}/fast-write.h)
target_include_directories(afd_fast_send PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(afd_fast_send PRIVATE -UNDEBUG)
add_test(NAME afd.fast_send COMMAND afd_fast_send)

add_executable(tcpip_udpqueue t_udpqueue.c)
target_include_directories(tcpip_udpqueue PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tcpip/include)
add_test(NAME tcpip.udp_receive_queue COMMAND tcpip_udpqueue)

host_c_test(NAME ndis.registry_type.export_name SOURCE t_registry_type_export.c COMPONENT ndis)
host_c_test(NAME ndis.registry_type.add_device SOURCE t_registry_type_add.c COMPONENT ndis)
host_c_test(NAME ndis.adapter_name.lwm_path SOURCE t_adapter_name_lwm.c COMPONENT ndis)
host_c_test(NAME ndis.adapter_name.im_name SOURCE t_adapter_name_im.c COMPONENT ndis)
host_c_test(NAME ndis.event_log_entry SOURCE t_event_log_entry.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_shutdown SOURCE t_ndis6_shutdown.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_sleep SOURCE t_ndis6_sleep.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_wake SOURCE t_ndis6_wake.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_wake_orders SOURCE t_ndis6_wake_orders.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_send_close SOURCE t_ndis6_send_close.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_power_switches SOURCE t_ndis6_power_switches.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_miniport_hold SOURCE t_ndis6_miniport_hold.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_restart_in_place SOURCE t_ndis6_restart_in_place.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_queued_start SOURCE t_ndis6_queued_start.c COMPONENT ndis)
host_c_test(NAME ndis.wdi_connection_settings SOURCE t_wdi_connection_settings.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_oid_queue SOURCE t_ndis6_oid_queue.c COMPONENT ndis)
host_c_test(NAME ndis.e1000_rx_return SOURCE t_e1000_rx_return.c COMPONENT e1000e)
host_c_test(NAME ndis.e1000_wake SOURCE t_e1000_wake.c COMPONENT e1000e)
host_c_test(NAME ndis.dc21x4_power SOURCE t_dc21x4_power.c COMPONENT dc21x4)
host_c_test(NAME ndis.basicnet_power SOURCE t_dc21x4_power.c DEFINES TEST_BASICNET_POWER NDIS620_MINIPORT NDIS_MINIPORT_DRIVER
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/dd/basicnet)
host_c_test(NAME ndis.netkvm_power SOURCE t_dc21x4_power.c DEFINES TEST_NETKVM_POWER NDIS60_MINIPORT NDIS_MINIPORT_DRIVER
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/dd/netkvm/Common ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/virtio)
enable_language(CXX)
host_c_test(NAME ndis.netcx_address_type SOURCE t_netcx_address_type.cpp COMPONENT netadaptercx DEFINES __nullptr=nullptr)
host_c_test(NAME ndis.wificx_task_completion SOURCE t_wificx_task_completion.cpp COMPONENT wificx DEFINES __nullptr=nullptr)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ndis_terminal_return_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/ndis/60thunk_rx.c
    FUNCTIONS Ndis6FilterTerminalReturn)
add_executable(ndis_terminal_return t_terminal_return.c ${CMAKE_CURRENT_BINARY_DIR}/ndis_terminal_return_code.h)
target_compile_options(ndis_terminal_return PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(ndis_terminal_return PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ndis.terminal_return_chain COMMAND ndis_terminal_return)

set(RSNA_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/rsna_supplicant)
set(WIFI_DRIVER_DIR ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/dd)
set(ar928x_SOURCES ar928x/ar928x.h ar928x/ar928x.c ar928x/pci.c ar928x/oid.c)
set(rt2800usb_SOURCES rt2800usb/rt2800usb.h rt2800usb/usb.c rt2800usb/mlme.c rt2800usb/oid.c)
foreach(Driver ar928x rt2800usb)
    list(TRANSFORM ${Driver}_SOURCES PREPEND ${WIFI_DRIVER_DIR}/)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${Driver}_crypto.c
        COMMAND ${CMAKE_COMMAND} -DKIND=${Driver} -DROOT=${LIBERNT_HOST_SOURCE_ROOT}
                -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/ar928x-crypto-test.c
                -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${Driver}_crypto.c -P ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ar928x-crypto-test.c ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
                ${${Driver}_SOURCES}
        VERBATIM)
    add_executable(ndis_${Driver}_crypto ${CMAKE_CURRENT_BINARY_DIR}/${Driver}_crypto.c
        ${RSNA_DIR}/rsna_ccmp.c ${RSNA_DIR}/rsna_aes.c ${RSNA_DIR}/rsna_cmac.c)
    target_compile_definitions(ndis_${Driver}_crypto PRIVATE _RSNA_HOST_TEST)
    target_compile_options(ndis_${Driver}_crypto PRIVATE -std=gnu11 -Wno-multichar -Wno-unused-function)
    target_include_directories(ndis_${Driver}_crypto PRIVATE ${RSNA_DIR})
    add_test(NAME ndis.${Driver}_crypto COMMAND ndis_${Driver}_crypto)
endforeach()
target_compile_definitions(ndis_rt2800usb_crypto PRIVATE DRIVER_RT2800USB)

add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/nwifi_privacy.c
    COMMAND ${CMAKE_COMMAND} -DKIND=nwifi -DROOT=${LIBERNT_HOST_SOURCE_ROOT}
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/nwifi-privacy-test.c
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/nwifi_privacy.c -P ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/nwifi-privacy-test.c ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
            ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/nwifi/msm.c
            ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/nwifi/supplicant.c
    VERBATIM)
add_executable(ndis_nwifi_privacy ${CMAKE_CURRENT_BINARY_DIR}/nwifi_privacy.c)
target_compile_options(ndis_nwifi_privacy PRIVATE -std=gnu11 -Wno-unused-function)
add_test(NAME ndis.nwifi_privacy COMMAND ndis_nwifi_privacy)

set(rx_source "${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/ndis")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/rx-types.h SOURCE ${rx_source}/60thunk_rx.c
    BLOCKS "#define NDIS6_RX_PARENT_CONTEXT_MAGIC" "} NDIS6_RX_NATIVE_CONTEXT, *PNDIS6_RX_NATIVE_CONTEXT")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/rx-terminal.h SOURCE ${rx_source}/60thunk_rx.c
    FUNCTIONS Ndis6RxAllocateParentContext Ndis6RxReleaseParentContext Ndis6RxAllocateNativeClone
              Ndis6RxAllocateResourcesClone Ndis6RxReleaseChain? Ndis6RxReturnNativeNetBufferList
              Ndis6RxFrameType? Ndis6RxAcceptsType? Ndis6RxBindingWantsFrame Ndis6RxIndicateChain? Ndis6FilterTerminalReceive)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/rx-return.h SOURCE ${rx_source}/60protodata.c
    FUNCTIONS NdisReturnNetBufferLists)
add_executable(ndis_receive_chain t_receive_chain.c ${CMAKE_CURRENT_BINARY_DIR}/rx-types.h
    ${CMAKE_CURRENT_BINARY_DIR}/rx-terminal.h ${CMAKE_CURRENT_BINARY_DIR}/rx-return.h)
target_include_directories(ndis_receive_chain PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(ndis_receive_chain PRIVATE -g -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ndis_receive_chain PRIVATE -fsanitize=address,undefined)
add_test(NAME ndis.receive_chain COMMAND ndis_receive_chain)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ndis_uptime_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/ndis/60util.c
    FUNCTIONS NdisGetSystemUpTimeEx)
add_executable(ndis_uptime t_ndis6_uptime.c ${CMAKE_CURRENT_BINARY_DIR}/ndis_uptime_code.h)
target_compile_options(ndis_uptime PRIVATE -std=gnu11 -g -Wall)
target_include_directories(ndis_uptime PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ndis.uptime COMMAND ndis_uptime)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ndis_parameters_code.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/ndis/60config.c
    FROM "static const WCHAR Ndis6ServicesKey")
add_executable(ndis_parameters t_ndis_parameters.c ${CMAKE_CURRENT_BINARY_DIR}/ndis_parameters_code.h)
target_include_directories(ndis_parameters PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ndis.driver_parameters COMMAND ndis_parameters)
