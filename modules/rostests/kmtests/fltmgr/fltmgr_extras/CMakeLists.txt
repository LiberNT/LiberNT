include_directories(../../include)

list(APPEND FLTMGREXTRAS_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    fltmgr_extras.c)

add_library(fltmgrextras_drv MODULE ${FLTMGREXTRAS_DRV_SOURCE})
set_module_type(fltmgrextras_drv kernelmodedriver)
target_link_libraries(fltmgrextras_drv kmtest_printf ${PSEH_LIB})
add_importlibs(fltmgrextras_drv fltmgr ntoskrnl hal)
target_compile_definitions(fltmgrextras_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET fltmgrextras_drv)
