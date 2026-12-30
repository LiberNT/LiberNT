
include_directories(../../include)

list(APPEND FLTMGRVOLINFO_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    fltmgr_volinfo.c)

add_library(fltmgrvolinfo_drv MODULE ${FLTMGRVOLINFO_DRV_SOURCE})
set_module_type(fltmgrvolinfo_drv kernelmodedriver)
target_link_libraries(fltmgrvolinfo_drv kmtest_printf ${PSEH_LIB})
add_importlibs(fltmgrvolinfo_drv fltmgr ntoskrnl hal)
target_compile_definitions(fltmgrvolinfo_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET fltmgrvolinfo_drv)
