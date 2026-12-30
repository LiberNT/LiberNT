
spec2def(cryptsvc.dll cryptsvc.spec)

add_library(cryptsvc MODULE
    cryptsvc.c
    cryptsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/cryptsvc.def)

set_module_type(cryptsvc win32dll UNICODE)
add_importlibs(cryptsvc advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET cryptsvc DESTINATION reactos/system32 FOR all)
