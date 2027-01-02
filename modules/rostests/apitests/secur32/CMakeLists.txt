include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)

list(APPEND SOURCE
    BlankPassword.c
    AppDllNames.c
    CurrentUser.c
    LocalGroupsBounds.c
    LogonAliasGroups.c
    LogonBuffers.c
    LogonFailure.c
    LogonLocalGroups.c
    LogonRights.c
    LogonTypes.c
    LsaConnection.c
    MessageBuffers.c
    Negotiate.c
    S4ULogon.c
    SchannelAlgs.c
    SchannelThreads.c
    TargetInfo.c
    UnboundRequests.c
    testlist.c)

add_executable(secur32_apitest ${SOURCE})
target_link_libraries(secur32_apitest wine ${PSEH_LIB})
set_module_type(secur32_apitest win32cui)
add_importlibs(secur32_apitest secur32 crypt32 netapi32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET secur32_apitest)
