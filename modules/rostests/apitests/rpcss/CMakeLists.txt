
include_directories(${CMAKE_CURRENT_BINARY_DIR})
set(OLD_IDL_FLAGS ${IDL_FLAGS})
set(IDL_FLAGS ${IDL_FLAGS} --prefix-server=s_ -Oicf)
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/wine/epm.idl)
set(IDL_FLAGS ${OLD_IDL_FLAGS})

add_executable(rpcss_apitest
    EpmMap.c
    testlist.c
    ${CMAKE_CURRENT_BINARY_DIR}/epm_c.c)

set_module_type(rpcss_apitest win32cui)
target_link_libraries(rpcss_apitest ${PSEH_LIB})
add_importlibs(rpcss_apitest rpcrt4 msvcrt kernel32)
add_rostests_file(TARGET rpcss_apitest)
