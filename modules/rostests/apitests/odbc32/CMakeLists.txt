
add_executable(odbc32_apitest AnsiNames.c testlist.c)
set_module_type(odbc32_apitest win32cui)
add_importlibs(odbc32_apitest odbc32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET odbc32_apitest)
