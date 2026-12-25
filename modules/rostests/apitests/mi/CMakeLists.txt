
list(APPEND SOURCE
    Association.c
    ClassInfo.c
    Client.c
    common.c
    ErrorDetails.c
    LastResult.c
    Method.c
    OperationStart.c
    Reference.c
    Subscription.c
    testlist.c)

add_executable(mi_apitest ${SOURCE})
set_module_type(mi_apitest win32cui)
add_importlibs(mi_apitest advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET mi_apitest)
