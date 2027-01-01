
include_directories(include ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl)

add_rpc_file(client ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/dhcpcsvc.idl PREFIX_CLIENT Client_ PREFIX_SERVER Server_)
add_rpc_file(server ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/dhcpcsvc.idl PREFIX_CLIENT Client_ PREFIX_SERVER Server_)

# Named so the host-native dhcpcsvc tests can order their build against these generated headers
add_custom_target(dhcpcsvc_rpc_headers DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc_c.h ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc_s.h)

spec2def(dhcpcsvc.dll dhcpcsvc.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    dhcp/adapter.c
    dhcp/alloc.c
    dhcp/api.c
    dhcp/compat.c
    dhcp/dhclient.c
    dhcp/dhcp6.c
    dhcp/dispatch.c
    dhcp/hash.c
    dhcp/options.c
    dhcp/retransmit.c
    dhcp/socket.c
    dhcp/tables.c
    dhcp/util.c
    dhcpcsvc.c)

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc_s.c
    ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc_stubs.c)

add_library(dhcpcsvc MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    dhcpcsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dhcpcsvc.def)

set_module_type(dhcpcsvc win32dll)
target_link_libraries(dhcpcsvc oldnames ${PSEH_LIB})
add_importlibs(dhcpcsvc ws2_32 rpcrt4 iphlpapi advapi32 msvcrt kernel32 ntdll)
add_pch(dhcpcsvc include/rosdhcp.h "${PCH_SKIP_SOURCE}")
add_cd_file(TARGET dhcpcsvc DESTINATION libernt/system32 FOR all)
