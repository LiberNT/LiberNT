
add_executable(driverquery_apitest commandline.c testlist.c)
set_module_type(driverquery_apitest win32cui)
add_importlibs(driverquery_apitest msvcrt kernel32)
add_rostests_file(TARGET driverquery_apitest)
