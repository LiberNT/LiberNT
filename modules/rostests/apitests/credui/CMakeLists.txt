
list(APPEND SOURCE
    CmdLinePrompt.c
    testlist.c)

add_executable(credui_apitest ${SOURCE})
set_module_type(credui_apitest win32cui)
add_importlibs(credui_apitest credui advapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET credui_apitest)
