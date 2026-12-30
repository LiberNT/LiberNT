
add_executable(dfrgui_apitest window.c testlist.c)
set_module_type(dfrgui_apitest win32cui)
add_importlibs(dfrgui_apitest user32 msvcrt kernel32)
add_rostests_file(TARGET dfrgui_apitest)
