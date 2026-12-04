#
# PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Build rules
# COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
#

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER)

list(APPEND SOURCE
    iwlax.c
    trans.c
    fw.c
    mvm.c
    scan.c
    ctxt.c
    ht.c
    rxba.c
    tx.c
    mlme.c
    oid.c
    iwlax.h
    iwlhw.h)

add_library(iwlax MODULE ${SOURCE} iwlax.rc)
set_module_type(iwlax kernelmodedriver)
add_importlibs(iwlax ndis ntoskrnl hal)
add_cd_file(TARGET iwlax DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(iwlax netiwlax.inf)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/iwlwifi-Qu-b0-hr-b0-77.ucode DESTINATION reactos/system32/drivers/intel NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/iwlwifi-Qu-c0-hr-b0-77.ucode DESTINATION reactos/system32/drivers/intel NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/LICENCE.iwlwifi_firmware DESTINATION reactos/3rdParty NO_CAB FOR all)
