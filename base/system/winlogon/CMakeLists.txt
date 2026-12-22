
include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl
    ${CMAKE_CURRENT_BINARY_DIR})

add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/winreg.idl)
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/wine/plugplay.idl)

list(APPEND SOURCE
    compositor.c
    devnodes.c
    environment.c
    netdrives.c
    notify.c
    remote.c
    rpcserver.c
    sas.c
    screensaver.c
    security.c
    setup.c
    shutdown.c
    winlogon.c
    wlx.c
    winlogon.h
    ${CMAKE_CURRENT_BINARY_DIR}/winreg_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/plugplay_c.c)

add_rc_deps(winlogon.rc ${CMAKE_CURRENT_SOURCE_DIR}/res/winlogon.ico)
add_executable(winlogon ${SOURCE} winlogon.rc)
target_link_libraries(winlogon wine win32ksys ${PSEH_LIB})
set_module_type(winlogon win32gui)
add_importlibs(winlogon user32 gdi32 advapi32 sechost userenv secur32 rpcrt4 mpr msvcrt kernel32 ntdll)
add_pch(winlogon winlogon.h SOURCE)
add_cd_file(TARGET winlogon DESTINATION reactos/system32 FOR all)
