
include_directories(
    ${CMAKE_CURRENT_BINARY_DIR}
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys/lsass)

add_rpc_files(server
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/lsa.idl)
add_custom_target(lsasrv_lsa_s_header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/lsa_s.h)

add_rpc_file(server ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/dssetup.idl
    ACF ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/dssetup.acf)
spec2def(lsasrv.dll lsasrv.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    authpackage.c
    authport.c
    database.c
    dssetup.c
    localcall.c
    lookup.c
    lsarpc.c
    lsasrv.c
    notify.c
    policy.c
    privileges.c
    registry.c
    security.c
    service.c
    session.c
    srm.c
    utils.c
    lsasrv.h
    ${CMAKE_CURRENT_BINARY_DIR}/dssetup_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/lsa_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/lsasrv_stubs.c)

add_library(lsasrv MODULE
    ${SOURCE}
    lsasrv.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lsasrv.def)

set_module_type(lsasrv win32dll UNICODE)
target_link_libraries(lsasrv wine ${PSEH_LIB})
add_importlibs(lsasrv samsrv rpcrt4 msvcrt kernel32 advapi32 ntdll)
add_pch(lsasrv lsasrv.h SOURCE)
add_cd_file(TARGET lsasrv DESTINATION libernt/system32 FOR all)
