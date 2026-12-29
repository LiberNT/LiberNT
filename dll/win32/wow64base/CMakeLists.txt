
spec2def(wow64base.dll wow64base.spec)

list(APPEND SOURCE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64base_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64base.def)

add_library(wow64base MODULE ${SOURCE})
set_module_type(wow64base win32dll)
add_importlibs(wow64base msvcrt kernel32 ntdll)
add_cd_file(TARGET wow64base DESTINATION reactos/system32 FOR all)
