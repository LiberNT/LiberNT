
list(APPEND SOURCE
    close.c
    create.c
    device.c
    dir.c
    dirctrl.c
    driver.c
    fastio.c
    fcb.c
    fsctl.c
    icb.c
    info.c
    read.c
    tag.c
    volinfo.c
    volume.c
    udfsp.h)

add_library(udfs MODULE ${SOURCE} udfs.rc)
set_module_type(udfs kernelmodedriver)
target_link_libraries(udfs ${PSEH_LIB} memcmp)
add_importlibs(udfs ntoskrnl hal)
add_pch(udfs udfsp.h SOURCE)
add_cd_file(TARGET udfs DESTINATION reactos/system32/drivers FOR all)
