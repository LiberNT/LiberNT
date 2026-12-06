
include_directories(../../include)

list(APPEND FLTSTAB_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    fltstab.c)

add_library(fltstab_drv MODULE ${FLTSTAB_DRV_SOURCE})
set_module_type(fltstab_drv kernelmodedriver)
target_link_libraries(fltstab_drv kmtest_printf ${PSEH_LIB})
add_importlibs(fltstab_drv fltmgr ntoskrnl hal)
target_compile_definitions(fltstab_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET fltstab_drv)

add_library(fltstabshim_drv MODULE fltstabshim.c)
set_module_type(fltstabshim_drv kernelmodedriver)
target_link_libraries(fltstabshim_drv ${PSEH_LIB})
add_importlibs(fltstabshim_drv fltmgr ntoskrnl hal)
add_rostests_file(TARGET fltstabshim_drv)
