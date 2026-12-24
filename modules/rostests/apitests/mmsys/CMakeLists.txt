
list(APPEND SOURCE
    SoundPanel.c
    testlist.c)

add_executable(mmsys_apitest ${SOURCE})
set_module_type(mmsys_apitest win32cui)
target_link_libraries(mmsys_apitest wine uuid)
add_importlibs(mmsys_apitest ole32 user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET mmsys_apitest)
