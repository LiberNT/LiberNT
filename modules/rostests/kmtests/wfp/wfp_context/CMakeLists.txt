include_directories(../../include)

list(APPEND WFPCONTEXT_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    wfp_context.c)

add_library(wfpcontext_drv MODULE ${WFPCONTEXT_DRV_SOURCE})
set_module_type(wfpcontext_drv kernelmodedriver)
target_link_libraries(wfpcontext_drv kmtest_printf uuid ${PSEH_LIB})
add_importlibs(wfpcontext_drv fwpkclnt ntoskrnl hal)
target_compile_definitions(wfpcontext_drv PRIVATE KMT_STANDALONE_DRIVER NDIS630)
add_rostests_file(TARGET wfpcontext_drv)
