
add_executable(wusa_apitest ExitCode.c testlist.c)
set_module_type(wusa_apitest win32cui)
add_importlibs(wusa_apitest msvcrt kernel32)
add_rostests_file(TARGET wusa_apitest)
