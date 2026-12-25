
include_directories(
    ${REACTOS_SOURCE_DIR}/dll/win32/netapi32
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/netlogon.idl)
spec2def(netlogon.dll netlogon.spec ADD_IMPORTLIB)

add_definitions(-DWIN32_LEAN_AND_MEAN=)

list(APPEND SOURCE
    netlogon.c
    rpcserver.c
    precomp.h)

list(APPEND PCH_SKIP_SOURCE
    ${REACTOS_SOURCE_DIR}/dll/win32/netapi32/cldap.c
    ${REACTOS_SOURCE_DIR}/dll/win32/netapi32/dclocator.c
    finddc.c)

add_library(netlogon MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    netlogon.rc
    ${CMAKE_CURRENT_BINARY_DIR}/netlogon_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/netlogon_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/netlogon.def)

set_module_type(netlogon win32dll UNICODE)
target_link_libraries(netlogon wine ${PSEH_LIB})
add_delay_importlibs(netlogon dnsapi netapi32)
add_importlibs(netlogon ws2_32 advapi32 rpcrt4 msvcrt kernel32 ntdll)
add_pch(netlogon precomp.h "${PCH_SKIP_SOURCE}")
add_cd_file(TARGET netlogon DESTINATION reactos/system32 FOR all)
