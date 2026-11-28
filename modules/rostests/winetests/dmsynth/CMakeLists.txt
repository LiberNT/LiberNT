
add_definitions(-DUSE_WINE_TODOS)
add_executable(dmsynth_winetest dmsynth.c testlist.c)
target_link_libraries(dmsynth_winetest uuid)
target_compile_definitions(dmsynth_winetest PRIVATE COBJMACROS= CONST_VTABLE)
target_compile_options(dmsynth_winetest PRIVATE "SHELL:-include strmif.h")
set_module_type(dmsynth_winetest win32cui)
add_importlibs(dmsynth_winetest oleaut32 ole32 dsound user32 msvcrt kernel32)
add_rostests_file(TARGET dmsynth_winetest)
