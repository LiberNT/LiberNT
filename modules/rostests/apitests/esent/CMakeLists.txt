
list(APPEND SOURCE
    InstanceCalls.c
    testlist.c)

add_executable(esent_apitest ${SOURCE})
target_link_libraries(esent_apitest wine ${PSEH_LIB})
set_module_type(esent_apitest win32cui)
add_importlibs(esent_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET esent_apitest)
