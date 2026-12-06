
include_directories(../include)

list(APPEND FSRTLUNCPROVIDER_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    FsRtlUncProvider_drv.c)

add_library(fsrtluncprovider_drv MODULE ${FSRTLUNCPROVIDER_DRV_SOURCE})
set_module_type(fsrtluncprovider_drv kernelmodedriver)
target_link_libraries(fsrtluncprovider_drv kmtest_printf ${PSEH_LIB})
add_importlibs(fsrtluncprovider_drv ntoskrnl hal)
target_compile_definitions(fsrtluncprovider_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET fsrtluncprovider_drv)
