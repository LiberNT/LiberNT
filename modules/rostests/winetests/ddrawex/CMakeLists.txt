
add_definitions(-DUSE_WINE_TODOS)
add_executable(ddrawex_winetest ddrawex.c surface.c testlist.c)
set_module_type(ddrawex_winetest win32cui)
add_importlibs(ddrawex_winetest user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET ddrawex_winetest)
