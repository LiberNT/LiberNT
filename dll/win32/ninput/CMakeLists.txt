spec2def(ninput.dll ninput.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    engine.c
    glide.c
    main.c
    ninput_private.h)

add_library(ninput MODULE
    ${SOURCE}
    ninput.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ninput.def)

set_module_type(ninput win32dll)
add_importlibs(ninput user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ninput DESTINATION reactos/system32 FOR all)
