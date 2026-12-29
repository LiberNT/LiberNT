#
# PROJECT:     LiberNT Realtek RTL8188EU USB Native 802.11 Miniport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     RTL8188ETV USB Native Wi-Fi miniport build rules
# COPYRIGHT:   Copyright 2026 LiberNT
#

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1)

list(APPEND SOURCE
    rtl8188eu.c
    rtl8188eu_usb.c
    rtl8188eu_hw.c
    rtl8188eu_mlme.c
    rtl8188eu_oid.c
    rtl8188eu.h
    rtl8188eu_reg.h
    rtl8188eu_tables.h)

include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/rsna_supplicant)

add_library(rtl8188eu MODULE ${SOURCE} rtl8188eu.rc)
set_module_type(rtl8188eu kernelmodedriver)
target_link_libraries(rtl8188eu rsna_supplicant)
add_importlibs(rtl8188eu ndis ntoskrnl hal usbd)
add_cd_file(TARGET rtl8188eu DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(rtl8188eu netrtl8188eu.inf)

foreach(_rtl8188eu_fw rtl8188eufw.bin LICENCE.rtlwifi_firmware.txt WHENCE)
    add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/${_rtl8188eu_fw}
        DESTINATION reactos/system32/drivers/realtek NO_CAB FOR all)
endforeach()
