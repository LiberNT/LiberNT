
add_executable(getmac_apitest getmac.c testlist.c)
set_module_type(getmac_apitest win32cui)
add_importlibs(getmac_apitest iphlpapi setupapi advapi32 msvcrt kernel32)
add_rostests_file(TARGET getmac_apitest)
