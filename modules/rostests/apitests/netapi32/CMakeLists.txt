
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/wkssvc.idl)

list(APPEND SOURCE
    DcLocator.c
    DsRoleGetPrimaryDomainInformation.c
    NetGetAadJoinInformation.c
    NetLocalGroupAddMembers.c
    NetLocalGroupEnum.c
    NetQueryDisplayInformation.c
    NetScheduleJobEnum.c
    NetStatisticsGet.c
    NetWkstaGetInfo.c
    NetUserAddSid.c
    NetUserEnum.c
    NetUserGetLocalGroups.c
    RemoteComputerSupports.c
    NetShareEnum.c
    NetUse.c
    NetrUseEnum.c
    ${CMAKE_CURRENT_BINARY_DIR}/wkssvc_c.c
    testlist.c)

add_executable(netapi32_apitest ${SOURCE})
target_link_libraries(netapi32_apitest wine ${PSEH_LIB})
set_module_type(netapi32_apitest win32cui)
add_importlibs(netapi32_apitest netapi32 advapi32 rpcrt4 msvcrt kernel32 ntdll)
add_rostests_file(TARGET netapi32_apitest)
