add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1
    -DNDIS_LEGACY_MINIPORT=1)

add_library(basicnet MODULE basicnet.c basicnet.h basicnet.rc)
set_module_type(basicnet kernelmodedriver)
target_link_libraries(basicnet basicnic)
add_importlibs(basicnet ndis ntoskrnl hal)
add_cd_file(TARGET basicnet DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(basicnet netbasic.inf)
