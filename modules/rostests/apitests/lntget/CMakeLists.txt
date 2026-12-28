
list(APPEND SOURCE
    gui.c
    lifecycle.c
    package.c
    testlist.c)

add_executable(lntget_apitest ${SOURCE})
set_module_type(lntget_apitest win32cui)
target_link_libraries(lntget_apitest uuid)
add_importlibs(lntget_apitest combase ole32 user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET lntget_apitest)
