
include_directories(../../include)

list(APPEND WFPSTATE_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    wfp_state.c)

add_library(wfpstate_drv MODULE ${WFPSTATE_DRV_SOURCE})
set_module_type(wfpstate_drv kernelmodedriver)
target_link_libraries(wfpstate_drv kmtest_printf ${PSEH_LIB})
add_importlibs(wfpstate_drv fwpkclnt ntoskrnl hal)
target_compile_definitions(wfpstate_drv PRIVATE KMT_STANDALONE_DRIVER NDIS630)
add_rostests_file(TARGET wfpstate_drv)
