
spec2def(lsm.dll lsm.spec)

add_library(lsm MODULE
    lsm.c
    sessionstate.c
    ${CMAKE_CURRENT_BINARY_DIR}/lsm.def)

set_module_type(lsm win32dll UNICODE)
add_importlibs(lsm advapi32 secur32 msvcrt kernel32 ntdll)
add_cd_file(TARGET lsm DESTINATION reactos/system32 FOR all)
