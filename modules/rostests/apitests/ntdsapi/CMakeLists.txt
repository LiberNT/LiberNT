
list(APPEND SOURCE
    CrackSpn.c
    DsBind.c
    GetSpn.c
    NoDirectory.c
    PasswordCredentials.c
    RdnValue.c
    testlist.c)

add_executable(ntdsapi_apitest ${SOURCE})
target_link_libraries(ntdsapi_apitest wine)
set_module_type(ntdsapi_apitest win32cui)
add_importlibs(ntdsapi_apitest ntdsapi msvcrt kernel32)
add_rostests_file(TARGET ntdsapi_apitest)
