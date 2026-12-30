spec2def(dataclen.dll dataclen.spec)

list(APPEND SOURCE
    cleaner.c
    dataclen.c
    textbag.c
    dataclen.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dataclen.def)

add_library(dataclen MODULE ${SOURCE})
add_idl_reg_scripts(dataclen registry classes.idl)
set_module_type(dataclen win32dll UNICODE)
target_link_libraries(dataclen uuid wine wine_dll_register)
add_importlibs(dataclen shell32 shlwapi oleaut32 ole32 user32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dataclen DESTINATION reactos/system32 FOR all)
