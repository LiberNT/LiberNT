
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmscript_winetest dmscript.c testlist.c)
target_compile_definitions(dmscript_winetest PRIVATE CONST_VTABLE)
set_module_type(dmscript_winetest win32cui)
add_importlibs(dmscript_winetest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmscript_winetest)
