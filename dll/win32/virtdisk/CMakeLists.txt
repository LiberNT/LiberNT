
spec2def(virtdisk.dll virtdisk.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    virtdisk.c
    ${CMAKE_CURRENT_BINARY_DIR}/virtdisk_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/virtdisk.def)

add_library(virtdisk MODULE ${SOURCE})
set_module_type(virtdisk win32dll)
add_importlibs(virtdisk msvcrt kernel32 ntdll)
add_cd_file(TARGET virtdisk DESTINATION reactos/system32 FOR all)
