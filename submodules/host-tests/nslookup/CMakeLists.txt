# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     nslookup reply host test
# COPYRIGHT:   Copyright 2026 LiberNT

set(NSLOOKUP_STUB_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)
foreach(Header windef.h winbase.h winsock2.h ws2tcpip.h tchar.h iphlpapi.h)
    file(WRITE ${NSLOOKUP_STUB_DIR}/${Header} "#include \"hostwin.h\"\n")
endforeach()
add_executable(nslookup_reply t_reply.c)
target_include_directories(nslookup_reply PRIVATE ${NSLOOKUP_STUB_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
                           ${REACTOS_HOST_SOURCE_ROOT}/base/applications/network/nslookup)
target_compile_options(nslookup_reply PRIVATE -std=gnu11 -g -O1 -fno-strict-aliasing -fsanitize=address -w)
target_link_options(nslookup_reply PRIVATE -fsanitize=address)
add_test(NAME nslookup.reply COMMAND nslookup_reply)
set_tests_properties(nslookup.reply PROPERTIES TIMEOUT 120)
