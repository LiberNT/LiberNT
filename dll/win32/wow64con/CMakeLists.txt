
spec2def(wow64con.dll wow64con.spec)

list(APPEND SOURCE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64con_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64con.def)

add_library(wow64con MODULE ${SOURCE})
set_module_type(wow64con win32dll)
add_importlibs(wow64con msvcrt kernel32 ntdll)
add_cd_file(TARGET wow64con DESTINATION reactos/system32 FOR all)
