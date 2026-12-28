
add_library(ndissg_drv MODULE NdisSgDma_drv.c NdisIfStatistics_drv.c)
set_module_type(ndissg_drv kernelmodedriver)
add_importlibs(ndissg_drv ndis ntoskrnl hal)
add_rostests_file(TARGET ndissg_drv)
configure_file(kmtest_ndissg.inf ${CMAKE_CURRENT_BINARY_DIR}/kmtest_ndissg.inf COPYONLY)
add_rostests_file(FILE "${CMAKE_CURRENT_BINARY_DIR}/kmtest_ndissg.inf")

add_executable(ndis_ifstats NdisIfStatistics_user.c)
set_module_type(ndis_ifstats win32cui)
target_link_libraries(ndis_ifstats wine)
add_importlibs(ndis_ifstats newdev iphlpapi ws2_32 advapi32 msvcrt kernel32 ntdll)
add_dependencies(ndis_ifstats ndissg_drv)
add_rostests_file(TARGET ndis_ifstats)
