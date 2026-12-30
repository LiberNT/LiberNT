
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmband_winetest dmband.c testlist.c)
target_link_libraries(dmband_winetest uuid)
set_module_type(dmband_winetest win32cui)
add_importlibs(dmband_winetest oleaut32 ole32 msvcrt kernel32)
add_rostests_file(TARGET dmband_winetest)
