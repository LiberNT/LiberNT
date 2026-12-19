
list(APPEND SOURCE
    CardDatabase.c
    testlist.c)

add_executable(winscard_apitest ${SOURCE})
set_module_type(winscard_apitest win32cui)
add_importlibs(winscard_apitest winscard advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET winscard_apitest)
