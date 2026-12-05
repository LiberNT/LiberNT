
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmcompos_winetest dmcompos.c testlist.c)
set_module_type(dmcompos_winetest win32cui)
add_importlibs(dmcompos_winetest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmcompos_winetest)
