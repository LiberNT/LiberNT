
add_executable(netsh_apitest commandline.c errors.c interface.c ipv4.c testlist.c)
set_module_type(netsh_apitest win32cui)
target_link_libraries(netsh_apitest uuid)
add_importlibs(netsh_apitest iphlpapi setupapi ole32 advapi32 ws2_32 msvcrt kernel32)
add_delay_importlibs(netsh_apitest wlanapi)
add_rostests_file(TARGET netsh_apitest)
