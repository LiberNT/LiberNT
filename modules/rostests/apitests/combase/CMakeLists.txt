list(APPEND SOURCE
    RestrictedErrorInfo.c
    testlist.c)

add_executable(combase_apitest ${SOURCE})
set_module_type(combase_apitest win32cui)
target_link_libraries(combase_apitest uuid)
add_importlibs(combase_apitest ole32 oleaut32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET combase_apitest)
