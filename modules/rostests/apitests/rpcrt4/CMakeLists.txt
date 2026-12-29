
include_directories(${CMAKE_CURRENT_BINARY_DIR})
set(OLD_IDL_FLAGS ${IDL_FLAGS})
set(IDL_FLAGS ${IDL_FLAGS} --prefix-server=s_ -Oicf)
add_rpc_files(client embedded.idl clientlocal.idl generichandle.idl linger.idl)
add_rpc_files(server embedded.idl clientlocal.idl generichandle.idl linger.idl)
add_rpc_files(client pickle.idl)
set(IDL_FLAGS ${OLD_IDL_FLAGS})

list(APPEND SOURCE
    AsyncCall.c
    BindingCopy.c
    CertPrincipal.c
    ClientLocal.c
    ContextBinding.c
    CustomMarshal.c
    EndpointSecurity.c
    EmbeddedPointers.c
    ErrorRecords.c
    GenericHandle.c
    HttpChallenge.c
    InterfaceGroup.c
    InterfaceIid.c
    Linger.c
    Ndr64Exports.c
    ProxyFactory.c
    RpcMisc.c
    RpcSsAllocate.c
    ServerRestart.c
    TypePickling.c
    testlist.c
    ${CMAKE_CURRENT_BINARY_DIR}/embedded_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/embedded_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/clientlocal_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/clientlocal_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/generichandle_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/generichandle_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/linger_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/linger_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/pickle_c.c)

add_executable(rpcrt4_apitest ${SOURCE})
target_link_libraries(rpcrt4_apitest uuid wine ${PSEH_LIB})
set_module_type(rpcrt4_apitest win32cui)
add_importlibs(rpcrt4_apitest ole32 rpcrt4 advapi32 ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET rpcrt4_apitest)
