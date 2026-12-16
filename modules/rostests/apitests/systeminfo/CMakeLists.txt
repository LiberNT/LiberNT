
add_executable(systeminfo_apitest commandline.c testlist.c)
set_module_type(systeminfo_apitest win32cui)
add_importlibs(systeminfo_apitest msvcrt kernel32)
add_rostests_file(TARGET systeminfo_apitest)
