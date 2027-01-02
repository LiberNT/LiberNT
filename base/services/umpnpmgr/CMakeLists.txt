
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(server ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/pnp.idl ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/pnpsw.idl ${LIBERNT_SOURCE_DIR}/sdk/include/wine/plugplay.idl)

# Named so the host-native umpnpmgr test can order its build against these generated headers
add_custom_target(umpnpmgr_rpc_headers DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/pnp_s.h ${CMAKE_CURRENT_BINARY_DIR}/pnpsw_s.h ${CMAKE_CURRENT_BINARY_DIR}/plugplay_s.h)
spec2def(umpnpmgr.dll umpnpmgr.spec ADD_IMPORTLIB)

add_library(umpnpmgr MODULE
    disable.c
    hwprofile.c
    eject.c
    event.c
    install.c
    listener.c
    rpcserver.c
    swdevice.c
    umpnpmgr.c
    umpnpmgr.rc
    ${CMAKE_CURRENT_BINARY_DIR}/pnp_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/pnpsw_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/plugplay_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/umpnpmgr_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/umpnpmgr.def)

target_link_libraries(umpnpmgr wdmguid ${PSEH_LIB})
set_module_type(umpnpmgr win32dll UNICODE)
add_importlibs(umpnpmgr advapi32 rpcrt4 userenv shlwapi msvcrt user32 kernel32 ntdll)
add_cd_file(TARGET umpnpmgr DESTINATION libernt/system32 FOR all)
