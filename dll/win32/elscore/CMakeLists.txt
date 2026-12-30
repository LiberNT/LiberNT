spec2def(elscore.dll elscore.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    language.c
    main.c
    scripts.c
    transliteration.c
    elscore_private.h)

add_library(elscore MODULE
    ${SOURCE}
    elscore.rc
    ${CMAKE_CURRENT_BINARY_DIR}/elscore.def)

set_module_type(elscore win32dll)
add_importlibs(elscore msvcrt kernel32 ntdll)
add_cd_file(TARGET elscore DESTINATION reactos/system32 FOR all)
