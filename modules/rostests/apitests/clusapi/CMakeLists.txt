
list(APPEND SOURCE
    NoService.c
    testlist.c)

add_executable(clusapi_apitest ${SOURCE})
set_module_type(clusapi_apitest win32cui)
add_importlibs(clusapi_apitest advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET clusapi_apitest)
