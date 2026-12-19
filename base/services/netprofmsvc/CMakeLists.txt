spec2def(netprofmsvc.dll netprofmsvc.spec)

add_library(netprofmsvc MODULE
    netprofmsvc.c
    profile.c
    netprofmsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/netprofmsvc.def)

target_link_libraries(netprofmsvc uuid)
set_module_type(netprofmsvc win32dll UNICODE)
add_importlibs(netprofmsvc iphlpapi ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET netprofmsvc DESTINATION reactos/system32 FOR all)
