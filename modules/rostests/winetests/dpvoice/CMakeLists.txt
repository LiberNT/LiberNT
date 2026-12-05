
add_definitions(-DUSE_WINE_TODOS)
add_executable(dpvoice_winetest voice.c testlist.c)
target_link_libraries(dpvoice_winetest uuid)
set_module_type(dpvoice_winetest win32cui)
add_importlibs(dpvoice_winetest dpnet ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET dpvoice_winetest)
