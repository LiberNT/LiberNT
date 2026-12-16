
include_directories(
    ${CMAKE_CURRENT_BINARY_DIR}
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl
    ${REACTOS_SOURCE_DIR}/base/services/seclogon)
set(OLD_IDL_FLAGS ${IDL_FLAGS})
set(IDL_FLAGS ${IDL_FLAGS} -Oicf)
add_rpc_files(server ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/seclogon.idl)
set(IDL_FLAGS ${OLD_IDL_FLAGS})

list(APPEND SOURCE
    LogonOwnership.c
    testlist.c
    ${CMAKE_CURRENT_BINARY_DIR}/seclogon_s.c)

add_executable(seclogon_apitest ${SOURCE})
target_compile_definitions(seclogon_apitest PRIVATE UNICODE _UNICODE)
target_link_libraries(seclogon_apitest wine)
set_module_type(seclogon_apitest win32cui)
add_importlibs(seclogon_apitest userenv advapi32 rpcrt4 msvcrt kernel32 ntdll)
add_rostests_file(TARGET seclogon_apitest)
