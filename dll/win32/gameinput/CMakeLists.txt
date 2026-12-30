
spec2def(gameinput.dll gameinput.spec)

list(APPEND SOURCE
    gameinput.c
    ${CMAKE_CURRENT_BINARY_DIR}/gameinput_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/gameinput.def)

add_library(gameinput MODULE ${SOURCE})
set_module_type(gameinput win32dll)
target_compile_definitions(gameinput PRIVATE __WINESRC__ _GAMEINPUT_)
target_link_libraries(gameinput wine wine_dll_canunload)
add_importlibs(gameinput msvcrt kernel32 ntdll)
add_cd_file(TARGET gameinput DESTINATION reactos/system32 FOR all)
set_wine_module(gameinput)
