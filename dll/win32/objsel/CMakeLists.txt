
spec2def(objsel.dll objsel.spec)

list(APPEND SOURCE
    find.c
    objsel.c
    picker.c
    selection.c
    window.c
    picker.h)

add_library(objsel MODULE
    ${SOURCE}
    objsel.rc
    ${CMAKE_CURRENT_BINARY_DIR}/objsel.def)

set_module_type(objsel win32dll UNICODE)
add_idl_reg_scripts(objsel registry objsel_classes.idl)
target_link_libraries(objsel uuid wine wine_dll_canunload wine_dll_register)
add_importlibs(objsel user32 comctl32 netapi32 oleaut32 ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET objsel DESTINATION reactos/system32 FOR all)
