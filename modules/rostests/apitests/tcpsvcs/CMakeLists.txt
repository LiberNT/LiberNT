
include_directories(${REACTOS_SOURCE_DIR}/base/services/tcpsvcs)

add_executable(tcpsvcs_apitest
    LogToFileOOM.c
    testlist.c)

set_module_type(tcpsvcs_apitest win32cui)
target_compile_definitions(tcpsvcs_apitest PRIVATE UNICODE _UNICODE)
add_importlibs(tcpsvcs_apitest ws2_32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET tcpsvcs_apitest)
