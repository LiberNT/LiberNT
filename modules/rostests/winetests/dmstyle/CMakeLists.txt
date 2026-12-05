
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmstyle_winetest dmstyle.c testlist.c)
set_module_type(dmstyle_winetest win32cui)
add_importlibs(dmstyle_winetest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmstyle_winetest)
