
#
# DisplayClassInstall
#
add_library(dispclass_drv MODULE DisplayClassInstall_drv.c)
set_module_type(dispclass_drv kernelmodedriver)
add_importlibs(dispclass_drv ntoskrnl hal)
add_rostests_file(TARGET dispclass_drv)

#
# DxgkEnumHeldRelations
#
add_library(dxgkdisplay_mp MODULE DxgkDisplay_mp.c)
set_module_type(dxgkdisplay_mp kernelmodedriver)
target_link_libraries(dxgkdisplay_mp displib)
add_importlibs(dxgkdisplay_mp ntoskrnl hal)
add_rostests_file(TARGET dxgkdisplay_mp)

add_executable(dxgkenum_child DxgkEnumHeldRelations_child.c)
set_module_type(dxgkenum_child win32cui)
add_importlibs(dxgkenum_child user32 msvcrt kernel32)
add_rostests_file(TARGET dxgkenum_child)

add_library(dxgkenumheld_filter MODULE DxgkAsyncStart_filter.c)
set_module_type(dxgkenumheld_filter kernelmodedriver)
add_importlibs(dxgkenumheld_filter ntoskrnl hal)
add_rostests_file(TARGET dxgkenumheld_filter)

#
# DxgkAsyncStart
#
add_library(dxgkasyncstart_mp MODULE DxgkAsyncStart_mp.c)
set_module_type(dxgkasyncstart_mp kernelmodedriver)
target_link_libraries(dxgkasyncstart_mp displib)
add_importlibs(dxgkasyncstart_mp ntoskrnl hal)
add_rostests_file(TARGET dxgkasyncstart_mp)

#
# T007Wddm: full (non-DOD) miniport declaring the 0xF000 family base
#
add_library(t007wddm_mp MODULE T007Wddm_mp.c)
set_module_type(t007wddm_mp kernelmodedriver)
target_link_libraries(t007wddm_mp displib)
add_importlibs(t007wddm_mp ntoskrnl hal)
add_rostests_file(TARGET t007wddm_mp)

add_library(dxgkasyncstart_filter MODULE DxgkAsyncStart_filter.c)
set_module_type(dxgkasyncstart_filter kernelmodedriver)
add_importlibs(dxgkasyncstart_filter ntoskrnl hal)
add_rostests_file(TARGET dxgkasyncstart_filter)
