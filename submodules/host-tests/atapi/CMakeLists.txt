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
host_extract(${CMAKE_CURRENT_BINARY_DIR}/scsi_translate.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/ide/atapi/scsi.c
    FUNCTIONS AtaReqSetFixedSenseData AtaReqTranslateRequest)
host_c_test(NAME atapi.range_rejection SOURCE t_range_rejection.c COMPONENT atapi
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR} SOURCES ${CMAKE_CURRENT_BINARY_DIR}/scsi_translate.h)
