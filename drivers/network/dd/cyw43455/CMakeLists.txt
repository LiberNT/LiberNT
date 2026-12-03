# PROJECT:     ReactOS Broadcom/Cypress CYW43xx Native 802.11 Miniport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     CYW43xx Native Wi-Fi miniport build rules
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1)

list(APPEND SOURCE
    cyw43455.c
    sdio.c
    chip.c
    fwselect.c
    fwil.c
    oid.c
    pcie.c
    msgbuf.c
    cyw43455.h
    fwselect.h)

add_library(cyw43455 MODULE ${SOURCE} cyw43455.rc)
target_link_libraries(cyw43455 sdbuslib fdtdrv)
set_module_type(cyw43455 kernelmodedriver)
add_importlibs(cyw43455 ndis ntoskrnl hal)
add_cd_file(TARGET cyw43455 DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(cyw43455 cyw43455.inf)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43430-sdio.bin DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43430-sdio.clm_blob DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43430-sdio.txt DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43455-sdio.bin DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43455-sdio.clm_blob DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43455-sdio.txt DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43456-sdio.bin DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/brcmfmac43456-sdio.clm_blob DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)

set(CYW43455_NVRAM_DIR "" CACHE PATH "Directory holding brcmfmac*-sdio*.txt board NVRAM files to install")
if(CYW43455_NVRAM_DIR)
    file(GLOB _cyw43455_nvram ${CYW43455_NVRAM_DIR}/brcmfmac*-sdio*.txt)
    foreach(_cyw43455_nvram_file ${_cyw43455_nvram})
        add_cd_file(FILE ${_cyw43455_nvram_file} DESTINATION reactos/system32/drivers/brcm NO_CAB FOR all)
    endforeach()
endif()
