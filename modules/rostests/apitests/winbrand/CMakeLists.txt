add_executable(winbrand_apitest format.c testlist.c)
set_module_type(winbrand_apitest win32cui)
add_importlibs(winbrand_apitest msvcrt kernel32)
add_rostests_file(TARGET winbrand_apitest)
