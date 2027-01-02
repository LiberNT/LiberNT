# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Network debugger host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME kdnet.share SOURCE t_kdshare.c COMPONENT kdnet)
host_c_test(NAME kdnet.crash_relay SOURCE t_crash_relay.c COMPONENT kdnet)
host_c_test(NAME kdnet.adapter_change SOURCE t_adapter_change.c COMPONENT kdnet
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/base/kdnet/kdnet.c)
host_c_test(NAME kdnet.usb_takeover SOURCE t_usb_takeover.c COMPONENT kd_usbnet)
host_c_test(NAME kdnet.realtek_transmit SOURCE t_realtek_transmit.c COMPONENT basicnic)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/kd_enable_extracted.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/kd64/kdenable.c
    FUNCTIONS KdEnableDebuggerWithLock KdDisableDebuggerWithLock)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/kd_lifecycle_extracted.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/kd/kdlifecycle.c
    FUNCTIONS KdSave KdRestore)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/kd_netio_extracted.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/kd/kdnetio.c
    FUNCTIONS KdpNetSleep? KdpNetPollBreakIn)
host_c_test(NAME kdnet.poll_disabled SOURCE t_poll_disabled.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/kd_enable_extracted.h ${CMAKE_CURRENT_BINARY_DIR}/kd_lifecycle_extracted.h
            ${CMAKE_CURRENT_BINARY_DIR}/kd_netio_extracted.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT})
