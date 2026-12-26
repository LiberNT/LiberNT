
add_executable(netshell_apitest ConnectionManager.c NcIsValidConnectionName.c testlist.c)
set_module_type(netshell_apitest win32cui)
target_link_libraries(netshell_apitest uuid)
add_importlibs(netshell_apitest ole32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET netshell_apitest)
