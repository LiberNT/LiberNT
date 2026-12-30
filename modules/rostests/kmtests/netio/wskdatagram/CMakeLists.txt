include_directories(../../include)

list(APPEND WSKDATAGRAM_DRV_SOURCE
    ../../kmtest_drv/kmtest_standalone.c
    wskdatagram.c)

add_library(wskdatagram_drv MODULE ${WSKDATAGRAM_DRV_SOURCE})
set_module_type(wskdatagram_drv kernelmodedriver)
target_link_libraries(wskdatagram_drv kmtest_printf uuid ${PSEH_LIB})
add_importlibs(wskdatagram_drv netio ndis ntoskrnl hal)
target_compile_definitions(wskdatagram_drv PRIVATE KMT_STANDALONE_DRIVER NDIS630)
add_rostests_file(TARGET wskdatagram_drv)
