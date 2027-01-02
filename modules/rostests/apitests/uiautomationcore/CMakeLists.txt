
list(APPEND SOURCE
    CacheRequest.c
    EventIds.c
    ClassFactory.c
    testlist.c)

add_executable(uiautomationcore_apitest ${SOURCE})
target_link_libraries(uiautomationcore_apitest wine uuid)
set_module_type(uiautomationcore_apitest win32cui)
add_importlibs(uiautomationcore_apitest uiautomationcore oleaut32 ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET uiautomationcore_apitest)
