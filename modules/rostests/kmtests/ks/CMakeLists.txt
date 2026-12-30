
include_directories(../include)

list(APPEND KSPIN_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    KsPin_drv.c)

add_library(kspin_drv MODULE ${KSPIN_DRV_SOURCE})
set_module_type(kspin_drv kernelmodedriver)
target_link_libraries(kspin_drv kmtest_printf ${PSEH_LIB})
add_importlibs(kspin_drv ks ntoskrnl hal)
target_compile_definitions(kspin_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET kspin_drv)

# A driver that uses bdasup.sys cannot be loaded without it
add_library(ksbda_drv MODULE ../kmtest_drv/kmtest_standalone.c KsAv.c KsBda_drv.c KsTest.c)
set_module_type(ksbda_drv kernelmodedriver)
target_link_libraries(ksbda_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ksbda_drv bdasup ks ntoskrnl hal)
target_compile_definitions(ksbda_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET ksbda_drv)
