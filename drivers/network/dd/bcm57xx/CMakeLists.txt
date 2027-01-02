
add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1
    -DNDIS_LEGACY_MINIPORT=1)

list(APPEND SOURCE
    bcm57xx.c
    hw.c
    bcm57xx.h
    hw.h)

add_library(bcm57xx MODULE ${SOURCE} bcm57xx.rc)
add_pch(bcm57xx bcm57xx.h SOURCE)
set_module_type(bcm57xx kernelmodedriver)
add_importlibs(bcm57xx ndis ntoskrnl hal)
add_cd_file(TARGET bcm57xx DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(bcm57xx netbcm57.inf)
