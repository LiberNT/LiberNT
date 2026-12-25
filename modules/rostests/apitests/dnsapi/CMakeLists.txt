
list(APPEND SOURCE
    AddressName.c
    CacheMiss.c
    DnsQuery.c
    DnsQueryTwoAdapters.c
    HostsFile.c
    QueryName.c
    RecordNames.c
    ResolverCore.c
    ServerOrder.c
    ReverseLoopback.c
    testlist.c)

add_executable(dnsapi_apitest ${SOURCE})
target_include_directories(dnsapi_apitest PRIVATE
    ${REACTOS_SOURCE_DIR}/dll/win32/dnsapi
    ${REACTOS_BINARY_DIR}/dll/win32/dnsapi
    ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/adns/src
    ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/adns/adns_win32)
target_link_libraries(dnsapi_apitest wine)
set_module_type(dnsapi_apitest win32cui)
add_dependencies(dnsapi_apitest dnsapi)
add_importlibs(dnsapi_apitest ws2_32 dnsapi iphlpapi advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dnsapi_apitest)
