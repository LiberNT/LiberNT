
list(APPEND SOURCE
    DomainBind.c
    EscapeFilter.c
    SecurityOptions.c
    testlist.c)

add_executable(wldap32_apitest ${SOURCE})
target_link_libraries(wldap32_apitest wine)
set_module_type(wldap32_apitest win32cui)
add_importlibs(wldap32_apitest wldap32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET wldap32_apitest)
