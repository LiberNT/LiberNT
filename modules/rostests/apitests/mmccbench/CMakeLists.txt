add_executable(mmccbench_apitest commandline.c testlist.c)
set_module_type(mmccbench_apitest win32cui)
add_importlibs(mmccbench_apitest msvcrt kernel32)
add_rostests_file(TARGET mmccbench_apitest)
