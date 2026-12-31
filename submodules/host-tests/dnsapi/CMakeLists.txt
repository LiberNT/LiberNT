# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DNS API host tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

find_package(Threads REQUIRED)
host_c_test(NAME dnsapi.local_name SOURCE local_name.c COMPONENT dnsapi DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME dnsapi.local_host_name SOURCE local_host_name.c COMPONENT dnsapi DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME dnsapi.resolver_servers SOURCE resolver_servers.c COMPONENT dnsapi
    DEFINES _POSIX_C_SOURCE=200809L LIBS Threads::Threads)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/all_dns_servers.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/dnsapi/stubs.c
    BLOCKS "typedef struct _DNS_SERVER_LIST" "} DNS_SERVER_LIST"
    FUNCTIONS AddDnsServer AppendAllDnsServers QueryDnsServerAddrArray)
host_c_test(NAME dnsapi.all_dns_servers SOURCE all_dns_servers.c COMPONENT dnsapi
    DEFINES _POSIX_C_SOURCE=200809L
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/all_dns_servers.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
