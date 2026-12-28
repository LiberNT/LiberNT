# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Bluetooth driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME bluetooth.a2dp_shutdown_events SOURCE t_a2dp_shutdown_events.c COMPONENT btha2dp)
host_c_test(NAME bluetooth.bthusb_pending_reads SOURCE t_bthusb_pending_reads.c COMPONENT bthusb)
host_c_test(NAME bluetooth.vbthhci_d0exit_ready SOURCE t_vbthhci_d0exit_ready.c COMPONENT vbthhci)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/rtk_core_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/rtkbtfw/rtkbtfw.c
    BLOCKS "#define RTK_EPATCH_SIGNATURE" "#define RTK_DOWNLOAD_CHUNK"
    FUNCTIONS RtkBtGet16 RtkBtGet32 RtkBtPut32 RtkBtFixUartConfig RtkBtFindCorePatch? RtkBtBuildPatch)
add_executable(rtk_core t_rtk_core.c ${CMAKE_CURRENT_BINARY_DIR}/rtk_core_code.h)
target_include_directories(rtk_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME bluetooth.rtk_core COMMAND rtk_core)

set(RSNA ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/rsna_supplicant)
host_c_test(NAME bluetooth.pairing SOURCE t_pairing.c COMPONENT bthmini
    SOURCES ${RSNA}/rsna_aes.c ${RSNA}/rsna_cmac.c ${RSNA}/rsna_p256.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/tray_radio.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/shell/explorer/trayflyouts.cpp
    FUNCTIONS TfyAddDevice)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/device_info.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/bluetoothapis/main.c
    FUNCTIONS device_info_from_bth_info)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/scan.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/applications/systemsettings/page_devices.cpp
    FUNCTIONS DeviceInRange)
host_c_test(NAME bluetooth.radiostate SOURCE t_radiostate.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/scan.h ${CMAKE_CURRENT_BINARY_DIR}/tray_radio.h ${CMAKE_CURRENT_BINARY_DIR}/device_info.h)
host_c_test(NAME bluetooth.gatt SOURCE t_gatt.c COMPONENT bthmini)
host_c_test(NAME bluetooth.sdp_one_channel SOURCE t_sdp_one_channel.c COMPONENT bthmini)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/authremove.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/bluetoothapis/main.c
    FUNCTIONS radio_auth_event)
host_c_test(NAME bluetooth.authremove SOURCE t_authremove.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/authremove.h)
