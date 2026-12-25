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

add_executable(afd_sendwindow afd/sendwindow-test.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/afd/afd/sendwindow.c)
target_include_directories(afd_sendwindow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/afd)
target_compile_options(afd_sendwindow PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME afd.send_window_lifetime COMMAND afd_sendwindow)

add_executable(tcpip_udpqueue t_udpqueue.c)
target_include_directories(tcpip_udpqueue PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/tcpip/include)
add_test(NAME tcpip.udp_receive_queue COMMAND tcpip_udpqueue)

host_c_test(NAME ndis.registry_type.export_name SOURCE t_registry_type_export.c COMPONENT ndis)
host_c_test(NAME ndis.registry_type.add_device SOURCE t_registry_type_add.c COMPONENT ndis)
host_c_test(NAME ndis.adapter_name.lwm_path SOURCE t_adapter_name_lwm.c COMPONENT ndis)
host_c_test(NAME ndis.adapter_name.im_name SOURCE t_adapter_name_im.c COMPONENT ndis)
host_c_test(NAME ndis.event_log_entry SOURCE t_event_log_entry.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_shutdown SOURCE t_ndis6_shutdown.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_restart_in_place SOURCE t_ndis6_restart_in_place.c COMPONENT ndis)
host_c_test(NAME ndis.ndis6_queued_start SOURCE t_ndis6_queued_start.c COMPONENT ndis)
host_c_test(NAME ndis.wdi_connection_settings SOURCE t_wdi_connection_settings.c COMPONENT ndis)
host_c_test(NAME ndis.e1000_rx_return SOURCE t_e1000_rx_return.c COMPONENT e1000e)
enable_language(CXX)
host_c_test(NAME ndis.netcx_address_type SOURCE t_netcx_address_type.cpp COMPONENT netadaptercx DEFINES __nullptr=nullptr)
host_c_test(NAME ndis.wificx_task_completion SOURCE t_wificx_task_completion.cpp COMPONENT wificx DEFINES __nullptr=nullptr)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ndis_terminal_return_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/ndis/ndis/60thunk_rx.c
    FUNCTIONS Ndis6FilterTerminalReturn)
add_executable(ndis_terminal_return t_terminal_return.c ${CMAKE_CURRENT_BINARY_DIR}/ndis_terminal_return_code.h)
target_compile_options(ndis_terminal_return PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(ndis_terminal_return PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ndis.terminal_return_chain COMMAND ndis_terminal_return)

set(RSNA_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/rsna_supplicant)
set(WIFI_DRIVER_DIR ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd)
set(ar928x_SOURCES ar928x/ar928x.h ar928x/ar928x.c ar928x/pci.c ar928x/oid.c)
set(rt2800usb_SOURCES rt2800usb/rt2800usb.h rt2800usb/usb.c rt2800usb/mlme.c rt2800usb/oid.c)
foreach(Driver ar928x rt2800usb)
    list(TRANSFORM ${Driver}_SOURCES PREPEND ${WIFI_DRIVER_DIR}/)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${Driver}_crypto.c
        COMMAND ${CMAKE_COMMAND} -DKIND=${Driver} -DROOT=${REACTOS_HOST_SOURCE_ROOT}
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
    COMMAND ${CMAKE_COMMAND} -DKIND=nwifi -DROOT=${REACTOS_HOST_SOURCE_ROOT}
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/nwifi-privacy-test.c
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/nwifi_privacy.c -P ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/nwifi-privacy-test.c ${CMAKE_CURRENT_SOURCE_DIR}/wificrypto.cmake
            ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/nwifi/msm.c
            ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/nwifi/supplicant.c
    VERBATIM)
add_executable(ndis_nwifi_privacy ${CMAKE_CURRENT_BINARY_DIR}/nwifi_privacy.c)
target_compile_options(ndis_nwifi_privacy PRIVATE -std=gnu11 -Wno-unused-function)
add_test(NAME ndis.nwifi_privacy COMMAND ndis_nwifi_privacy)
