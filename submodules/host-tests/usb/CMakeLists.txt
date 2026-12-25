# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     USB host controller host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

host_c_test(NAME usb.xhci_dma_mapping SOURCE t_xhci_dma_mapping.c COMPONENT usbxhci)
host_c_test(NAME usb.usbport_dump_context SOURCE t_usbport_dump_context.c COMPONENT usbport)
host_c_test(NAME usb.lntuas_dump SOURCE t_lntuas_dump.c COMPONENT lntuas)
host_c_test(NAME usb.xhci_isoch_endpoint SOURCE t_xhci_isoch_endpoint.c COMPONENT usbxhci)
host_c_test(NAME usb.xhci_event_ring SOURCE t_xhci_event_ring.c COMPONENT usbxhci)
host_c_test(NAME usb.rndis_ncm_ntb_size SOURCE t_rndis_ncm_ntb_size.c COMPONENT usbrndis)
host_c_test(NAME usb.xhci_slot_topology SOURCE t_xhci_slot_topology.c COMPONENT usbxhci)
host_c_test(NAME usb.hidusb_hid_descriptor SOURCE t_hidusb_hid_descriptor.c COMPONENT hidusb)
host_c_test(NAME usb.config_total_length.usbccgp SOURCE t_config_total_length_ccgp.c COMPONENT usbccgp)
host_c_test(NAME usb.config_total_length.usbstor SOURCE t_config_total_length_stor.c COMPONENT usbstor)
host_c_test(NAME usb.config_total_length.bthusb SOURCE t_config_total_length_bth.c COMPONENT bthusb)
host_c_test(NAME usb.hidusb_select_config SOURCE t_hidusb_select_config.c COMPONENT hidusb)
host_c_test(NAME usb.usbohci_split_halt SOURCE t_usbohci_split_halt.c COMPONENT usbohci)
host_c_test(NAME usb.usbport_flags SOURCE t_usbport_flags.c COMPONENT usbport)
host_c_test(NAME usb.usbport_endpoint_flags SOURCE t_usbport_endpoint_flags.c COMPONENT usbport)
host_c_test(NAME usb.usbport_async_callback SOURCE t_usbport_async_callback.c COMPONENT usbport)
host_c_test(NAME usb.ufx_notification SOURCE t_ufx_notification.c COMPONENT ufx01000)
host_c_test(NAME usb.usbhub_pdo_list SOURCE t_usbhub_pdo_list.c COMPONENT usbhub)
host_c_test(NAME usb.usbhub_boot_reattach SOURCE t_usbhub_boot_reattach.c COMPONENT usbhub)
host_c_test(NAME usb.usbport_failed_start SOURCE t_usbport_failed_start.c COMPONENT usbport)
host_c_test(NAME usb.usbport_restart_in_place SOURCE t_usbport_restart_in_place.c COMPONENT usbport)
host_c_test(NAME usb.usbport_restart_success SOURCE t_usbport_restart_success.c COMPONENT usbport)
host_c_test(NAME usb.usbhub_hub_descriptor SOURCE t_usbhub_hub_descriptor.c COMPONENT usbhub)
host_c_test(NAME usb.usbaudio_descriptors SOURCE t_usbaudio_descriptors.c COMPONENT usbaudio
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/kmtests/include)
host_c_test(NAME usb.usbport_closed_endpoint SOURCE t_usbport_closed_endpoint.c COMPONENT usbport)
host_c_test(NAME usb.usbaudio_volume SOURCE t_usbaudio_volume.c COMPONENT usbaudio)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbstor_config_scan_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbstor/descriptor.c
    FUNCTIONS USBSTOR_ScanConfigurationDescriptor)
add_executable(usb_usbstor_config_scan t_usbstor_config_scan.c ${CMAKE_CURRENT_BINARY_DIR}/usbstor_config_scan_code.h)
target_compile_options(usb_usbstor_config_scan PRIVATE -std=gnu11 -O1 -g -w)
target_include_directories(usb_usbstor_config_scan PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME usb.usbstor_config_scan COMMAND usb_usbstor_config_scan)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbstor_start_interface_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbstor/descriptor.c
    FUNCTIONS USBSTOR_ScanConfigurationDescriptor)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbstor_start_device_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbstor/fdo.c
    FUNCTIONS USBSTOR_FdoHandleStartDevice)
add_executable(usb_usbstor_start_interface t_usbstor_start_interface.c ${CMAKE_CURRENT_BINARY_DIR}/usbstor_start_interface_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/usbstor_start_device_code.h)
target_compile_options(usb_usbstor_start_interface PRIVATE -std=gnu11 -O1 -g -w)
target_include_directories(usb_usbstor_start_interface PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME usb.usbstor_start_interface COMMAND usb_usbstor_start_interface)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbport_config_length_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbport/device.c
    FUNCTIONS USBPORT_IsDescriptorInRange? USBPORT_GetInterfaceLength)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbport_config_parse_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbport/device.c
    FUNCTIONS USBPORT_ParseConfigurationDescriptor)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/usbport_config_open_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbport/device.c
    FUNCTIONS USBPORT_OpenInterface)
add_executable(usb_usbport_config_walk t_usbport_config_walk.c ${CMAKE_CURRENT_BINARY_DIR}/usbport_config_length_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/usbport_config_parse_code.h ${CMAKE_CURRENT_BINARY_DIR}/usbport_config_open_code.h)
target_compile_options(usb_usbport_config_walk PRIVATE -std=gnu11 -O1 -g -w)
target_include_directories(usb_usbport_config_walk PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME usb.usbport_config_walk COMMAND usb_usbport_config_walk)

# xHCI miniport start/stop unwind host regression test: compiles the real
# miniport translation unit against a kernel shim and drives StartController
# failure exits with allocation injection against an emulated register file.
add_executable(usbxhci_startunwind startunwind/t_startunwind.c)
target_include_directories(usbxhci_startunwind PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/startunwind/shim
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbxhci
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/ddk
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include)
target_compile_definitions(usbxhci_startunwind PRIVATE _WIN64 HOSTSHIM_NO_CASSERT)
target_compile_options(usbxhci_startunwind PRIVATE -fms-extensions -fshort-wchar -fgnu89-inline -w)
add_test(NAME usb.xhci_startunwind COMMAND usbxhci_startunwind)
