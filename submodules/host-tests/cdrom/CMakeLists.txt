# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     CD-ROM class driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cdrom_start_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/class/cdrom/init.c
    FUNCTIONS DeviceEvtSelfManagedIoInit)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cdrom_remove_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/class/cdrom/cdrom.c
    FUNCTIONS DeviceEvtSelfManagedIoCleanup)
host_c_test(NAME cdrom.device_count SOURCE t_device_count.c COMPONENT cdrom
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/cdrom_start_code.h ${CMAKE_CURRENT_BINARY_DIR}/cdrom_remove_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cdrom_unlock_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/class/cdrom/common.c
    FUNCTIONS DeviceUnlockExclusive)
host_c_test(NAME cdrom.verify_flag SOURCE t_verify_flag.c COMPONENT cdrom
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/cdrom_unlock_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
