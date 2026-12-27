spec2def(bcp47mrm.dll bcp47mrm.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    bcp47mrm.c)

add_library(bcp47mrm MODULE
    ${SOURCE}
    bcp47mrm.rc
    ${CMAKE_CURRENT_BINARY_DIR}/bcp47mrm.def)

set_module_type(bcp47mrm win32dll)
add_importlibs(bcp47mrm msvcrt kernel32 ntdll)
add_cd_file(TARGET bcp47mrm DESTINATION reactos/system32 FOR all)
