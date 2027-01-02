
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

add_library(dxgkasyncstart_filter MODULE DxgkAsyncStart_filter.c)
set_module_type(dxgkasyncstart_filter kernelmodedriver)
add_importlibs(dxgkasyncstart_filter ntoskrnl hal)
add_rostests_file(TARGET dxgkasyncstart_filter)

#
# DxgkWin32kHandOver
#
spec2def(dxgkwin32khandover_drv.sys dxgkwin32khandover_drv.spec)
add_library(dxgkwin32khandover_drv MODULE
    ../kmtest_drv/kmtest_standalone.c
    DxgkWin32kHandOver_drv.c
    ${CMAKE_CURRENT_BINARY_DIR}/dxgkwin32khandover_drv.def)
set_module_type(dxgkwin32khandover_drv kernelmodedriver)
target_link_libraries(dxgkwin32khandover_drv kmtest_printf ${PSEH_LIB})
add_importlibs(dxgkwin32khandover_drv ntoskrnl hal)
target_compile_definitions(dxgkwin32khandover_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET dxgkwin32khandover_drv)
