
list(APPEND SOURCE
    FileLocation.c
    SchemeProvider.c
    UrlRetrieval.c
    testlist.c)

add_executable(cryptnet_apitest ${SOURCE})
target_link_libraries(cryptnet_apitest wine)
set_module_type(cryptnet_apitest win32cui)
add_delay_importlibs(cryptnet_apitest cryptnet)
add_importlibs(cryptnet_apitest crypt32 advapi32 ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET cryptnet_apitest)
