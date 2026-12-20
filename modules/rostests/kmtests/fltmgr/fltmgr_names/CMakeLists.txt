include_directories(../../include)

list(APPEND FLTMGRNAMES_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    fltmgr_names.c)

add_library(fltmgrnames_drv MODULE ${FLTMGRNAMES_DRV_SOURCE})
set_module_type(fltmgrnames_drv kernelmodedriver)
target_link_libraries(fltmgrnames_drv kmtest_printf ${PSEH_LIB})
add_importlibs(fltmgrnames_drv fltmgr ntoskrnl hal)
target_compile_definitions(fltmgrnames_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET fltmgrnames_drv)
