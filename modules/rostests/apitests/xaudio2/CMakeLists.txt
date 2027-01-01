
add_executable(xaudio2_apitest
    CreateVoice.c
    testlist.c)

set_module_type(xaudio2_apitest win32cui)
target_link_libraries(xaudio2_apitest uuid wine)
add_importlibs(xaudio2_apitest winmm ole32 msvcrt kernel32)
add_dependencies(xaudio2_apitest dxsdk)
add_rostests_file(TARGET xaudio2_apitest)
