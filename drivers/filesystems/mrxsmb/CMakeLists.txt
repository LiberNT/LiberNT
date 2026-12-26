#[=[
PROJECT:     LiberNT SMB client redirector
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build mrxsmb
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

list(APPEND SOURCE
    driver.c
    channel.c
    ops.c
    ops_write.c
    ops_setinfo.c
    ops_fsctl.c
    ops_lock.c
    ops_flush.c
    ops_notify.c
    ops_pipe.c
    ops_query.c
    ops_security.c
    mrxsmb.h
    mrxsmb_write.h)

add_definitions(-DRDBSS_TRACKER)

add_library(mrxsmb MODULE ${SOURCE} mrxsmb.rc)
set_module_type(mrxsmb kernelmodedriver)
target_link_libraries(mrxsmb rdbsslib rxce copysup memcmp ${PSEH_LIB})
add_importlibs(mrxsmb ntoskrnl hal)

add_cd_file(TARGET mrxsmb DESTINATION reactos/system32/drivers FOR all)
add_registry_inf(mrxsmb_reg.inf)
