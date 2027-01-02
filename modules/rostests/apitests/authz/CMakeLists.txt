add_executable(authz_apitest ResourceManager.c SecurityEventSource.c testlist.c)
set_module_type(authz_apitest win32cui)
add_importlibs(authz_apitest authz advapi32 msvcrt kernel32)
add_rostests_file(TARGET authz_apitest)
