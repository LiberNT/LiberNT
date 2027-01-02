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
set(ATAPI_CHANNEL ${ATAPI_SOURCE}/channel.c ${ATAPI_SOURCE}/channame.c ${ATAPI_SOURCE}/devlist.c ${ATAPI_SOURCE}/fdo.c)
set(ATAPI_DEVICE ${ATAPI_SOURCE}/devpnp.c ${ATAPI_SOURCE}/devid.c ${ATAPI_SOURCE}/devobject.c)
set(ATAPI_PORT ${ATAPI_SOURCE}/portstate.c ${ATAPI_SOURCE}/portqueue.c ${ATAPI_SOURCE}/devqueue.c ${ATAPI_SOURCE}/reqsend.c
    ${ATAPI_SOURCE}/reqcomplete.c ${ATAPI_SOURCE}/scsi.c ${ATAPI_SOURCE}/dev_error.c ${ATAPI_SOURCE}/dev_power.c
    ${ATAPI_SOURCE}/enum.c ${ATAPI_DEVICE} ${ATAPI_SOURCE}/dev_timings.c)
host_c_test(NAME atapi.port_state SOURCE t_port_state.c COMPONENT atapi SOURCES ${ATAPI_PORT} ${ATAPI_CHANNEL} LIBS pthread)
host_c_test(NAME atapi.power SOURCE t_power.c COMPONENT atapi SOURCES ${ATAPI_PORT} ${ATAPI_CHANNEL} LIBS pthread)
host_c_test(NAME atapi.device_ids SOURCE t_device_ids.c COMPONENT atapi OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address
    SOURCES ${ATAPI_DEVICE} ${ATAPI_SOURCE}/enum.c ${ATAPI_SOURCE}/atapi.c)
host_c_test(NAME atapi.device_pnp SOURCE t_device_pnp.c COMPONENT atapi SOURCES ${ATAPI_PORT} ${ATAPI_CHANNEL} LIBS pthread)
host_c_test(NAME atapi.channel SOURCE t_channel.c COMPONENT atapi DEFINES _vsnprintf=ChannelPrint
    SOURCES ${ATAPI_CHANNEL} ${ATAPI_SOURCE}/atapi.c ${ATAPI_SOURCE}/enum.c ${ATAPI_DEVICE})
