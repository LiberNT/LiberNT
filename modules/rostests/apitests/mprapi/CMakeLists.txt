
list(APPEND SOURCE
    InfoBlock.c
    testlist.c)

add_executable(mprapi_apitest ${SOURCE})
set_module_type(mprapi_apitest win32cui)
add_importlibs(mprapi_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET mprapi_apitest)
