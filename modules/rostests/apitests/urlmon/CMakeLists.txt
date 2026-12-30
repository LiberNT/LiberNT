
add_executable(urlmon_apitest SchemaParse.c ZoneMapping.c testlist.c)
set_module_type(urlmon_apitest win32cui)
add_importlibs(urlmon_apitest urlmon ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET urlmon_apitest)
