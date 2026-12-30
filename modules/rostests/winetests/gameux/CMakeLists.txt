
add_definitions(-DUSE_WINE_TODOS)
add_executable(gameux_winetest gameexplorer.c gamestatistics.c testlist.c rsrc.rc)
target_link_libraries(gameux_winetest uuid)
set_module_type(gameux_winetest win32cui)
add_importlibs(gameux_winetest shlwapi oleaut32 ole32 advapi32 shell32 msvcrt kernel32)
add_rostests_file(TARGET gameux_winetest)
