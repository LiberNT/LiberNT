
add_executable(webservices_apitest CustomChannel.c NamedPipe.c StreamReader.c testlist.c)
target_link_libraries(webservices_apitest wine)
set_module_type(webservices_apitest win32cui)
add_importlibs(webservices_apitest webservices msvcrt kernel32 ntdll)
add_rostests_file(TARGET webservices_apitest)
