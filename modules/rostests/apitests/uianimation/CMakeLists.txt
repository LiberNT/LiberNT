
list(APPEND SOURCE
    Animation.c
    testlist.c)

add_executable(uianimation_apitest ${SOURCE})
target_link_libraries(uianimation_apitest wine uuid)
set_module_type(uianimation_apitest win32cui)
add_importlibs(uianimation_apitest ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET uianimation_apitest)
