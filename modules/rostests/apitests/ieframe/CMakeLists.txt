
list(APPEND SOURCE
    BrowserEvents.c InternetShortcutIcon.c
    InternetShortcutSave.c
    WebBrowserNavigate.c
    testlist.c)

add_executable(ieframe_apitest ${SOURCE})
set_module_type(ieframe_apitest win32cui)
target_link_libraries(ieframe_apitest ${PSEH_LIB} uuid)
add_importlibs(ieframe_apitest hlink shell32 shlwapi ole32 oleaut32 user32 gdi32 urlmon msvcrt kernel32)
add_rostests_file(TARGET ieframe_apitest)
