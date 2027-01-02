
list(APPEND SOURCE
    AssistiveUtility.c
    CursorObject.c
    RoleStateText.c
    testlist.c)

add_executable(oleacc_apitest ${SOURCE})
target_link_libraries(oleacc_apitest wine uuid)
set_module_type(oleacc_apitest win32cui)
add_importlibs(oleacc_apitest advapi32 oleacc oleaut32 ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET oleacc_apitest)
