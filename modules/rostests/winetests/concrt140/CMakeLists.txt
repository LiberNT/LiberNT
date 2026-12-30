
add_definitions(-DUSE_WINE_TODOS)
add_executable(concrt140_winetest concrt140.c testlist.c)
set_module_type(concrt140_winetest win32cui)
add_importlibs(concrt140_winetest msvcrt kernel32)
add_rostests_file(TARGET concrt140_winetest)
