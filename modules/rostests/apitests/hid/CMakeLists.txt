
list(APPEND SOURCE
    ReportFields.c
    testlist.c)

add_executable(hid_apitest ${SOURCE})
set_module_type(hid_apitest win32cui)
add_importlibs(hid_apitest hid msvcrt kernel32 ntdll)
add_rostests_file(TARGET hid_apitest)
