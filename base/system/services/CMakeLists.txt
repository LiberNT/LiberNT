
include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl
    ${CMAKE_CURRENT_BINARY_DIR})

add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/svcctl.idl)

# Named so the host-native services test can order its build against this generated header
add_custom_target(services_svcctl_s_header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/svcctl_s.h)

list(APPEND SOURCE
    bootconfig.c
    config.c
    database.c
    dependents.c
    delayedstart.c
    drvctl.c
    failure.c
    groupdb.c
    lock.c
    objsecurity.c
    rpcserver.c
    security.c
    services.c
    startrules.c
    trigger.c
    handles.h
    services.h
    ${CMAKE_CURRENT_BINARY_DIR}/svcctl_s.c)

add_executable(services ${SOURCE} services.rc)
target_link_libraries(services ${PSEH_LIB})

set_module_type(services win32gui UNICODE)
add_importlibs(services userenv user32 advapi32 rpcrt4 cfgmgr32 iphlpapi msvcrt kernel32 ntdll)
add_pch(services services.h SOURCE)
add_cd_file(TARGET services DESTINATION reactos/system32 FOR all)
