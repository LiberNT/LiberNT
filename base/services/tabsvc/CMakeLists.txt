
spec2def(tabsvc.dll tabsvc.spec)

add_library(tabsvc MODULE
    tabsvc.c
    tabsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/tabsvc.def)

set_module_type(tabsvc win32dll UNICODE)
add_importlibs(tabsvc advapi32 userenv wtsapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET tabsvc DESTINATION reactos/system32 FOR all)
