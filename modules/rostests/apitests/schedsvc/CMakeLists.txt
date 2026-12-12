
include_directories(
    ${CMAKE_CURRENT_BINARY_DIR}
    ${REACTOS_SOURCE_DIR}/base/services/schedsvc)

add_idl_headers(schedsvc_apitest_idlheaders ../../../../base/services/schedsvc/atsvc.idl)

add_executable(schedsvc_apitest
    RunjobOwnership.c
    testlist.c)

set_module_type(schedsvc_apitest win32cui)
add_importlibs(schedsvc_apitest rpcrt4 ole32 msvcrt kernel32 ntdll)
add_dependencies(schedsvc_apitest schedsvc_apitest_idlheaders)
add_rostests_file(TARGET schedsvc_apitest)
