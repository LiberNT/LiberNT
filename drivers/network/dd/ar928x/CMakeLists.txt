#
# PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     AR9280 PCIe Native Wi-Fi miniport build rules
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#              Copyright 2026 LiberNT
#

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1)

list(APPEND SOURCE
    ar928x.c
    pci.c
    hw.c
    mlme.c
    oid.c
    ar928x.h)

include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/rsna_supplicant)

add_library(ar928x MODULE ${SOURCE} ar928x.rc)
set_module_type(ar928x kernelmodedriver)
target_link_libraries(ar928x rsna_supplicant)
add_importlibs(ar928x ndis ntoskrnl hal)
add_cd_file(TARGET ar928x DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(ar928x netar928x.inf)
