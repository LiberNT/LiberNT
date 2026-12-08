add_executable(shutdown_apitest PowerOff.c testlist.c)
set_module_type(shutdown_apitest win32cui)
add_importlibs(shutdown_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET shutdown_apitest)
