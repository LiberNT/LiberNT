
add_executable(netsh_apitest commandline.c ifmonstrings.c testlist.c)
set_module_type(netsh_apitest win32cui)
add_importlibs(netsh_apitest msvcrt kernel32)
add_delay_importlibs(netsh_apitest wlanapi)
add_rostests_file(TARGET netsh_apitest)
