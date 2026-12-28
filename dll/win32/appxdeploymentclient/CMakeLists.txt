
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/appxsvc.idl)
spec2def(appxdeploymentclient.dll appxdeploymentclient.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    deployment.c
    main.c
    options.c
    package.c
    packageobject.c
    repository.c
    service.c
    vector.c
    private.h)

add_library(appxdeploymentclient MODULE ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/appxsvc_c.c ${CMAKE_CURRENT_BINARY_DIR}/appxdeploymentclient.def ${CMAKE_CURRENT_BINARY_DIR}/appxdeploymentclient_stubs.c)
add_idl_reg_scripts(appxdeploymentclient winrt classes.idl)
set_module_type(appxdeploymentclient win32dll)
target_compile_definitions(appxdeploymentclient PRIVATE __WINESRC__)
target_link_libraries(appxdeploymentclient appxindex ${PSEH_LIB} uuid wine wine_dll_canunload wine_dll_register)
add_importlibs(appxdeploymentclient combase shlwapi rpcrt4 advapi32 msvcrt kernel32 ntdll)
add_dependencies(appxdeploymentclient psdk)
add_cd_file(TARGET appxdeploymentclient DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(appxdeploymentclient)
