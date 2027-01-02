add_executable(slwga_apitest SLIsGenuineLocal.c testlist.c)
set_module_type(slwga_apitest win32cui)
add_importlibs(slwga_apitest msvcrt kernel32)
add_rostests_file(TARGET slwga_apitest)
