
list(APPEND SOURCE
    ProtocolHandlers.c
    TranslateURL.c
    testlist.c)

add_executable(url_apitest ${SOURCE})
target_link_libraries(url_apitest wine ${PSEH_LIB})
set_module_type(url_apitest win32cui)
add_importlibs(url_apitest user32 advapi32 ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET url_apitest)
