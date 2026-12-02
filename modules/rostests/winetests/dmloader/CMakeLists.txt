
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmloader_winetest loader.c testlist.c)
set_module_type(dmloader_winetest win32cui)
add_importlibs(dmloader_winetest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmloader_winetest)
