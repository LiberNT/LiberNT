spec2def(wow64axp32.dll wow64axp32.spec)

add_library(wow64axp32 MODULE
    wow64axp32.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64axp32.def)

set_module_type(wow64axp32 win32dll)
add_importlibs(wow64axp32 kernel32 user32 gdi32 msvcrt ntdll)
add_cd_file(TARGET wow64axp32 DESTINATION libernt/system32 FOR all)
