
#
# DxgkAsyncStart
#
add_library(dxgkasyncstart_mp MODULE DxgkAsyncStart_mp.c)
set_module_type(dxgkasyncstart_mp kernelmodedriver)
target_link_libraries(dxgkasyncstart_mp displib)
add_importlibs(dxgkasyncstart_mp ntoskrnl hal)
add_rostests_file(TARGET dxgkasyncstart_mp)

add_library(dxgkasyncstart_filter MODULE DxgkAsyncStart_filter.c)
set_module_type(dxgkasyncstart_filter kernelmodedriver)
add_importlibs(dxgkasyncstart_filter ntoskrnl hal)
add_rostests_file(TARGET dxgkasyncstart_filter)
