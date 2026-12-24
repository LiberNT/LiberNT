# PROJECT:     LiberNT Marvell Native 802.11 Miniport
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Marvell 88W8797 SDIO Native Wi-Fi miniport build rules
# COPYRIGHT:   Copyright 2026 LiberNT

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1)

list(APPEND SOURCE
    assoc.c
    bss.c
    conn.c
    frame.c
    io.c
    key.c
    mrvlwifi.c
    chip.c
    cmd.c
    fwdl.c
    oid.c
    port.c
    ps.c
    reorder.c
    scan.c
    sdio.c
    assoc.h
    cmd.h
    frame.h
    key.h
    fwdl.h
    mrvlwifi.h
    port.h
    ps.h
    reorder.h
    scan.h)

add_library(mrvlwifi MODULE ${SOURCE} mrvlwifi.rc)
target_link_libraries(mrvlwifi sdbuslib)
set_module_type(mrvlwifi kernelmodedriver)
add_importlibs(mrvlwifi ndis ntoskrnl hal)
add_cd_file(TARGET mrvlwifi DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(mrvlwifi mrvlwifi.inf)

foreach(_mrvl_fw sd8797_uapsta.bin LICENCE.Marvell WHENCE)
    add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/${_mrvl_fw}
        DESTINATION reactos/system32/drivers/mrvl NO_CAB FOR all)
endforeach()
