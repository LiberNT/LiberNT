
add_definitions(-DUSE_WINE_TODOS)
add_executable(msvcp60_winetest ios.c string.c testlist.c)
target_compile_definitions(msvcp60_winetest PRIVATE WINETEST_USE_DBGSTR_LONGLONG)
set_module_type(msvcp60_winetest win32cui)
add_importlibs(msvcp60_winetest msvcrt kernel32)
add_rostests_file(TARGET msvcp60_winetest)
