
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/wkssvc.idl)
spec2def(wkssvc.dll wkssvc.spec ADD_IMPORTLIB)

add_library(wkssvc MODULE
    directory.c
    domain.c
    info.c
    joindomain.c
    joinpassword.c
    machinestate.c
    rpcserver.c
    wkssvc.c
    wkssvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wkssvc_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/wkssvc.def)

set_module_type(wkssvc win32dll UNICODE)
target_link_libraries(wkssvc wine ${PSEH_LIB})
add_delay_importlibs(wkssvc dnsapi netapi32 wldap32)
add_importlibs(wkssvc secur32 advapi32 rpcrt4 msvcrt kernel32 ntdll)
add_cd_file(TARGET wkssvc DESTINATION reactos/system32 FOR all)
