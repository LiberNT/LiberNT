
add_definitions(-DUSE_WINE_TODOS)
add_executable(dpnet_winetest address.c client.c server.c thread.c testlist.c)
target_link_libraries(dpnet_winetest dxguid uuid)
set_module_type(dpnet_winetest win32cui)
add_importlibs(dpnet_winetest dpnet ole32 oleaut32 version advapi32 msvcrt kernel32)
add_rostests_file(TARGET dpnet_winetest)
