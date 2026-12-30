#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     ATA port driver host regression tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME atapi.mode_pages SOURCE t_mode_pages.c COMPONENT atapi)
host_c_test(NAME atapi.six_byte_lba SOURCE t_six_byte_lba.c COMPONENT atapi)
host_c_test(NAME atapi.request_queue SOURCE t_request_queue.c COMPONENT atapi LIBS pthread)
host_c_test(NAME atapi.error_lba SOURCE t_error_lba.c COMPONENT atapi)

set(ATAPI_SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/storage/ide/atapi)
host_c_test(NAME atapi.port_state SOURCE t_port_state.c COMPONENT atapi
    SOURCES ${ATAPI_SOURCE}/portstate.c ${ATAPI_SOURCE}/portqueue.c ${ATAPI_SOURCE}/devqueue.c ${ATAPI_SOURCE}/reqsend.c
        ${ATAPI_SOURCE}/reqcomplete.c ${ATAPI_SOURCE}/scsi.c ${ATAPI_SOURCE}/dev_error.c ${ATAPI_SOURCE}/dev_power.c ${ATAPI_SOURCE}/fdo.c
        ${ATAPI_SOURCE}/enum.c ${ATAPI_SOURCE}/pdo.c ${ATAPI_SOURCE}/dev_timings.c
    LIBS pthread)
