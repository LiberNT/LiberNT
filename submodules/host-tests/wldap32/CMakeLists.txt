# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Directory client tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(host_option_sources host_option_code.c)
foreach(name host_option port_number secure_option)
    host_c_test(NAME wldap32.${name} SOURCE t_${name}.c SOURCES ${${name}_sources}
                INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wldap32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/ldap/include
                         ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
                DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS WINVER=0xA00 _WIN32_WINNT=0xA00 _WINSOCK2API_ _WINSOCKAPI_
                OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()

# The library uses the real socket headers, those of the host stay out
host_c_test(NAME wldap32.ipv6_host SOURCE t_ipv6_host.c
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/crt ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/ldap/include
                     ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            DEFINES _DLL WINVER=0xA00 _WIN32_WINNT=0xA00 __u_char_defined _SYS_SELECT_H __timeval_defined)
