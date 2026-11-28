
add_definitions(-DUSE_WINE_TODOS)
add_executable(vcomp_winetest vcomp.c testlist.c)
target_compile_definitions(vcomp_winetest PRIVATE WINETEST_USE_DBGSTR_LONGLONG I64_MAX=_I64_MAX I64_MIN=_I64_MIN)
set_module_type(vcomp_winetest win32cui)
add_importlibs(vcomp_winetest msvcrt kernel32)
add_rostests_file(TARGET vcomp_winetest)
