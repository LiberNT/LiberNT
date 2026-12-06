include_directories(../../include)

list(APPEND IFTABLE_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    iftable.c)

add_library(iftable_drv MODULE ${IFTABLE_DRV_SOURCE})
set_module_type(iftable_drv kernelmodedriver)
target_link_libraries(iftable_drv kmtest_printf uuid ${PSEH_LIB})
add_importlibs(iftable_drv netio ndis ntoskrnl hal)
target_compile_definitions(iftable_drv PRIVATE KMT_STANDALONE_DRIVER NDIS630)
add_rostests_file(TARGET iftable_drv)
