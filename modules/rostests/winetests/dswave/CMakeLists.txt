
add_definitions(-DUSE_WINE_TODOS)
add_executable(dswave_winetest dswave.c testlist.c)
set_module_type(dswave_winetest win32cui)
add_importlibs(dswave_winetest ole32 msvcrt kernel32)
add_rostests_file(TARGET dswave_winetest)
