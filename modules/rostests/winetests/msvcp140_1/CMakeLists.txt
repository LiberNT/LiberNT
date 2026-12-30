
add_definitions(-DUSE_WINE_TODOS)
add_executable(msvcp140_1_winetest msvcp140_1.c testlist.c)
set_module_type(msvcp140_1_winetest win32cui)
add_importlibs(msvcp140_1_winetest msvcrt kernel32)
add_rostests_file(TARGET msvcp140_1_winetest)
