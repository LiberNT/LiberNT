#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Deterministic socket and request ownership tests for tftpd
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#

add_executable(tftpd_apitest GetInterfaces.cpp testlist.c)
target_include_directories(tftpd_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/services/tftpd)
target_compile_definitions(tftpd_apitest PRIVATE strcasecmp=_stricmp)
set_module_type(tftpd_apitest win32cui)
add_importlibs(tftpd_apitest advapi32 ws2_32 iphlpapi msvcrt kernel32)
add_rostests_file(TARGET tftpd_apitest)

add_executable(tftpd_cleanreq_apitest CleanReq.cpp cleanreq_testlist.c)
target_include_directories(tftpd_cleanreq_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/services/tftpd)
target_compile_definitions(tftpd_cleanreq_apitest PRIVATE strcasecmp=_stricmp)
set_module_type(tftpd_cleanreq_apitest win32cui)
add_importlibs(tftpd_cleanreq_apitest advapi32 ws2_32 iphlpapi msvcrt kernel32)
add_rostests_file(TARGET tftpd_cleanreq_apitest)

if (MSVC)
    # Same size_t conversions as the production tftpd target compiles with
    target_compile_options(tftpd_apitest PRIVATE /wd4267)
    target_compile_options(tftpd_cleanreq_apitest PRIVATE /wd4267)
endif()
