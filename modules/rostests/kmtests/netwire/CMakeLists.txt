list(APPEND NETWIRE_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    netwire.c)

add_library(netwire_drv MODULE ${NETWIRE_DRV_SOURCE})
set_module_type(netwire_drv kernelmodedriver)
target_link_libraries(netwire_drv kmtest_printf ${PSEH_LIB})
add_importlibs(netwire_drv ndis ntoskrnl hal)
target_compile_definitions(netwire_drv PRIVATE KMT_STANDALONE_DRIVER NDIS630)
add_rostests_file(TARGET netwire_drv)
