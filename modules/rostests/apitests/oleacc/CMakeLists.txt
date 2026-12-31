
list(APPEND SOURCE
    CursorObject.c
    RoleStateText.c
    WindowName.c
    testlist.c)

add_executable(oleacc_apitest ${SOURCE})
target_link_libraries(oleacc_apitest wine uuid)
set_module_type(oleacc_apitest win32cui)
add_importlibs(oleacc_apitest oleacc oleaut32 ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET oleacc_apitest)
