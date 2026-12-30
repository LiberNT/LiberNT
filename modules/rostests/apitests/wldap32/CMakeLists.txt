
add_executable(wldap32_apitest EscapeFilter.c testlist.c)
set_module_type(wldap32_apitest win32cui)
add_importlibs(wldap32_apitest wldap32 msvcrt kernel32)
add_rostests_file(TARGET wldap32_apitest)
