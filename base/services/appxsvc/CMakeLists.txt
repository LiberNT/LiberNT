
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/appxsvc.idl)
spec2def(appxsvc.dll appxsvc.spec)

add_library(appxsvc MODULE
    aliases.c
    appxsvc.c
    deploy.c
    extensions.c
    index.c
    launch.c
    manifest.c
    rpcserver.c
    stage.c
    appxsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/appxsvc_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/appxsvc.def)

set_module_type(appxsvc win32dll UNICODE)
target_link_libraries(appxsvc appxindex appxpackage zlib uuid)
add_delay_importlibs(appxsvc crypt32 shell32 wintrust)
add_importlibs(appxsvc userenv bcrypt xmllite shlwapi ole32 rpcrt4 advapi32 msvcrt kernel32 ntdll)
add_dependencies(appxsvc psdk)
add_cd_file(TARGET appxsvc DESTINATION reactos/system32 FOR all)
