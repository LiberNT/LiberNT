
add_executable(qmgr_apitest Transfer.c testlist.c)
target_link_libraries(qmgr_apitest wine uuid)
set_module_type(qmgr_apitest win32cui)
add_importlibs(qmgr_apitest ole32 ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET qmgr_apitest)
