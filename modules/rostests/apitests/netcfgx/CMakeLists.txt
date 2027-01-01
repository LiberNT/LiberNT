
add_executable(netcfgx_apitest InstallComponent.c testlist.c)
set_module_type(netcfgx_apitest win32cui)
target_link_libraries(netcfgx_apitest uuid)
add_importlibs(netcfgx_apitest setupapi ole32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET netcfgx_apitest)
