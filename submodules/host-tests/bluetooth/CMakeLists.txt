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
