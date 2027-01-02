
list(APPEND SOURCE
    DecoderStream.c
    ImageSizes.c
    Interpolation.c
    LargePalette.c
    testlist.c)

add_executable(windowscodecs_apitest ${SOURCE})
target_link_libraries(windowscodecs_apitest wine uuid ${PSEH_LIB})
set_module_type(windowscodecs_apitest win32cui)
add_importlibs(windowscodecs_apitest windowscodecs ole32 msvcrt kernel32)
add_rostests_file(TARGET windowscodecs_apitest)
