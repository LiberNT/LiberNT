#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     ATA port driver host regression tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME atapi.mode_pages SOURCE t_mode_pages.c COMPONENT atapi)
host_c_test(NAME atapi.six_byte_lba SOURCE t_six_byte_lba.c COMPONENT atapi)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/scsi_sense.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/ide/atapi/scsi.c
    FUNCTIONS AtaReqSetFixedSenseData AtaReqSetLbaInformation)
host_c_test(NAME atapi.error_lba SOURCE t_error_lba.c COMPONENT atapi
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR} SOURCES ${CMAKE_CURRENT_BINARY_DIR}/scsi_sense.h)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/flush_cache.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/ide/atapi/dev_power.c
    FUNCTIONS AtaDeviceGetFlushCacheCommand)
host_c_test(NAME atapi.sync_cache SOURCE t_sync_cache.c COMPONENT atapi
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR} SOURCES ${CMAKE_CURRENT_BINARY_DIR}/scsi_sense.h ${CMAKE_CURRENT_BINARY_DIR}/flush_cache.h)
