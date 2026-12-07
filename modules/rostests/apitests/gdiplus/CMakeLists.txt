
list(APPEND SOURCE
    EncoderParameters.c
    testlist.c)

add_executable(gdiplus_apitest ${SOURCE})
target_link_libraries(gdiplus_apitest uuid)
set_module_type(gdiplus_apitest win32cui)
add_importlibs(gdiplus_apitest gdiplus msvcrt kernel32)
add_rostests_file(TARGET gdiplus_apitest)
