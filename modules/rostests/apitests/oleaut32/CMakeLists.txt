
add_executable(oleaut32_apitest usrmarshal64.c testlist.c)
set_module_type(oleaut32_apitest win32cui)
add_importlibs(oleaut32_apitest msvcrt kernel32)
add_rostests_file(TARGET oleaut32_apitest)
