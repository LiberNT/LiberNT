# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NDIS WDI host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

host_c_test(NAME hal.chained_sg SOURCE t_hal_sg.c COMPONENT lib_hal_generic)

add_executable(ndis_rnr t_rnr.c)
target_include_directories(ndis_rnr PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_rnr PRIVATE -Wall -Wextra)
add_test(NAME ndis.rnr COMMAND ndis_rnr)

add_executable(ndis_poll t_poll.c)
target_include_directories(ndis_poll PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/ndis/include)
target_compile_options(ndis_poll PRIVATE -Wall -Wextra)
add_test(NAME ndis.poll COMMAND ndis_poll)

host_c_test(NAME afd.send_window_lifetime SOURCE afd/sendwindow-test.c COMPONENT afd OPTIONS -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address)
host_c_test(NAME afd.packet_completion_bytes SOURCE afd/packets-test.c COMPONENT afd)
host_c_test(NAME afd.transmit_position SOURCE afd/position-test.c COMPONENT afd)
host_c_test(NAME afd.fast_send SOURCE afd/fast-send-test.c COMPONENT afd)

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

host_c_test(NAME ndis.terminal_return_chain SOURCE t_terminal_return.c COMPONENT ndis)
host_c_test(NAME ndis.receive_chain SOURCE t_receive_chain.c COMPONENT ndis OPTIONS -fsanitize=address,undefined -fno-omit-frame-pointer
    LIBS -fsanitize=address,undefined)
host_c_test(NAME ndis.uptime SOURCE t_ndis6_uptime.c COMPONENT ndis)
host_c_test(NAME ndis.driver_parameters SOURCE t_ndis_parameters.c COMPONENT ndis)
