
add_executable(rsaenh_apitest VerifyContext.c testlist.c)
set_module_type(rsaenh_apitest win32cui)
add_importlibs(rsaenh_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET rsaenh_apitest)
