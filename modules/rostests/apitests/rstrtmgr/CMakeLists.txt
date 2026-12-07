
add_executable(rstrtmgr_apitest RmGetList.c testlist.c)
set_module_type(rstrtmgr_apitest win32cui)
add_importlibs(rstrtmgr_apitest rstrtmgr msvcrt kernel32 ntdll)
add_rostests_file(TARGET rstrtmgr_apitest)
