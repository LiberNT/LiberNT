
add_executable(hhctrl_apitest LongNames.c testlist.c)
set_module_type(hhctrl_apitest win32cui)
add_importlibs(hhctrl_apitest msvcrt kernel32)
add_rostests_file(TARGET hhctrl_apitest)
