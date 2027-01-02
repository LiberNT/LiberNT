
list(APPEND SOURCE
    StringSidEnd.c
    TransientObject.c
    testlist.c)

add_executable(sechost_apitest ${SOURCE})
set_module_type(sechost_apitest win32cui)
add_importlibs(sechost_apitest advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET sechost_apitest)
