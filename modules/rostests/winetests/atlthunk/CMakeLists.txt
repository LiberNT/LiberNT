
list(APPEND SOURCE
    atlthunk.c
    testlist.c)

add_executable(atlthunk_winetest ${SOURCE})
target_link_libraries(atlthunk_winetest wine)
set_module_type(atlthunk_winetest win32cui)
add_importlibs(atlthunk_winetest atlthunk msvcrt kernel32)
add_rostests_file(TARGET atlthunk_winetest)
