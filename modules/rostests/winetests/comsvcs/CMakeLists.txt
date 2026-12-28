
add_executable(comsvcs_winetest comsvcs.c guid.c property.c testlist.c)
target_compile_definitions(comsvcs_winetest PRIVATE CONST_VTABLE WINETEST_USE_DBGSTR_LONGLONG)
target_link_libraries(comsvcs_winetest wine uuid)
set_module_type(comsvcs_winetest win32cui)
add_importlibs(comsvcs_winetest ole32 oleaut32 msvcrt kernel32)
add_rostests_file(TARGET comsvcs_winetest)
