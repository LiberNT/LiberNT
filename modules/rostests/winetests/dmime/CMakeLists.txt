
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmime_winetest dmime.c testlist.c resource.rc)
target_compile_definitions(dmime_winetest PRIVATE __WINESRC__ WINETEST_USE_DBGSTR_LONGLONG)
target_include_directories(dmime_winetest BEFORE PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
set_module_type(dmime_winetest win32cui)
add_importlibs(dmime_winetest user32 ole32 dsound msvcrt kernel32)
add_rostests_file(TARGET dmime_winetest)
