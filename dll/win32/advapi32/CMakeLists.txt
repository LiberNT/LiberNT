
spec2def(advapi32.dll advapi32.spec ADD_IMPORTLIB)
add_definitions(-D_ADVAPI32_)

include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers/ksecdd
    ${LIBERNT_SOURCE_DIR}/sdk/lib/cryptlib
    ${CMAKE_CURRENT_BINARY_DIR})

add_rpc_files(client
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/eventlogrpc.idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/lsa.idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/seclogon.idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/svcctl.idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/winreg.idl)

list(APPEND SOURCE
    misc/appmgmt.c
    misc/traceguids.c
    misc/dllmain.c
    misc/encryption.c
    misc/evntrace.c
    misc/tracecallback.c
    misc/hwprofiles.c
    misc/logon.c
    misc/msi.c
    misc/perflib.c
    misc/seclogon.c
    misc/shutdown.c
    misc/sysfunc.c
    misc/unicode.c
    misc/wct.c
    misc/wmi.c
    sec/ac.c
    sec/audit.c
    sec/lsa.c
    sec/credprotect.c
    sec/misc.c
    sec/safer.c
    sec/sec.c
    sec/trustee.c
    service/eventlog.c
    service/rpc.c
    service/scm.c
    service/sctrl.c
    service/svcsecurity.c
    service/winreg.c
    token/token.c
    wine/cred.c
    wine/crypt.c
    wine/crypt_des.c
    wine/crypt_lmhash.c
    wine/security.c)

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/advapi32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/eventlogrpc_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/lsa_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/seclogon_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/svcctl_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/winreg_c.c)

add_custom_target(advapi32_rpc_headers DEPENDS
    ${CMAKE_CURRENT_BINARY_DIR}/eventlogrpc_c.h
    ${CMAKE_CURRENT_BINARY_DIR}/lsa_c.h
    ${CMAKE_CURRENT_BINARY_DIR}/seclogon_c.h
    ${CMAKE_CURRENT_BINARY_DIR}/svcctl_c.h
    ${CMAKE_CURRENT_BINARY_DIR}/winreg_c.h)

add_library(win32_registry_hkcr STATIC
    reg/hkcr.c
)

add_dependencies(win32_registry_hkcr advapi32_rpc_headers xdk)
target_link_libraries(win32_registry_hkcr ${PSEH_LIB})
target_compile_definitions(win32_registry_hkcr PRIVATE _KERNEL32_ UNICODE _UNICODE)

# This static library is for kernelbase and vista APIs in kernel32
add_library(win32_registry STATIC
    reg/reg.c
    reg/regtx.c
)

add_dependencies(win32_registry advapi32_rpc_headers xdk)
target_link_libraries(win32_registry win32_registry_hkcr ${PSEH_LIB})
target_compile_definitions(win32_registry PRIVATE _KERNEL32_ UNICODE _UNICODE)

add_library(advapi32 MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    advapi32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/advapi32.def)

set_module_type(advapi32 win32dll UNICODE ENTRYPOINT DllMain 12)
target_link_libraries(advapi32 win32_registry cryptlib csprng wine ${PSEH_LIB})
target_link_libraries(advapi32 etwtrace)
add_delay_importlibs(advapi32 cryptsp netapi32 secur32 user32 userenv)
add_importlibs(advapi32 sechost kernelbase rpcrt4 msvcrt kernel32 ntdll)
add_pch(advapi32 advapi32.h "${PCH_SKIP_SOURCE}")
add_cd_file(TARGET advapi32 DESTINATION libernt/system32 FOR all)
