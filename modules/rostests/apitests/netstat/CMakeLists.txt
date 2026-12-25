
add_executable(netstat_apitest EthernetStatistics.c testlist.c)
set_module_type(netstat_apitest win32cui)
add_importlibs(netstat_apitest iphlpapi ws2_32 msvcrt kernel32)
add_rostests_file(TARGET netstat_apitest)
