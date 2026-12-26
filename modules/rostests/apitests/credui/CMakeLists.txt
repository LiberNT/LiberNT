
list(APPEND SOURCE
    CmdLinePrompt.c
    CredPack.c
    LogonWindow.c
    PromptWindows.c
    ShowPassword.c
    testlist.c)

add_executable(credui_apitest ${SOURCE})
target_include_directories(credui_apitest PRIVATE ${REACTOS_SOURCE_DIR}/dll/win32/credui)
set_module_type(credui_apitest win32cui)
add_importlibs(credui_apitest credui advapi32 user32 gdi32 ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET credui_apitest)
