#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the SMB client engine host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

set(SmbIncludes ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/mrxsmb
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include)
host_c_test(NAME smbc.account SOURCE t_account.c)
host_c_test(NAME smbc.log SOURCE t_log.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.status SOURCE t_status.c)
# winsock2.h declares these itself; the C library of the host must not
host_c_test(NAME smbc.wait SOURCE t_wait.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.channel SOURCE t_channel.c COMPONENT mrxsmb)
host_c_test(NAME smbc.shutdown SOURCE t_shutdown.c COMPONENT mrxsmb)
host_c_test(NAME smbc.rdbss SOURCE t_rdbss.c COMPONENT rdbsslib)
host_c_test(NAME smbc.read SOURCE t_read.c COMPONENT mrxsmb)
host_c_test(NAME smbc.write SOURCE t_write.c COMPONENT mrxsmb)
host_c_test(NAME smbc.volume SOURCE t_volume.c COMPONENT mrxsmb)
host_c_test(NAME smbc.security SOURCE t_security.c COMPONENT mrxsmb)
host_c_test(NAME smbc.open SOURCE t_open.c COMPONENT mrxsmb)
host_c_test(NAME smbc.control SOURCE t_control.c COMPONENT mrxsmb)
host_c_test(NAME smbc.pipe SOURCE t_pipe.c COMPONENT mrxsmb)
host_c_test(NAME smbc.engine SOURCE t_engine.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.service SOURCE t_service.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.logon SOURCE t_logon.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.credstore SOURCE t_credstore.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.provider SOURCE t_provider.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/base/services/smbc ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.shares SOURCE t_shares.c INCLUDES ${SmbIncludes}
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.servers SOURCE t_servers.c
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.letters SOURCE t_letters.c INCLUDES ${SmbIncludes} DEFINES UNICODE _UNICODE)
host_c_test(NAME smbc.mappings SOURCE t_mappings.c INCLUDES ${SmbIncludes}
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.readahead SOURCE t_readahead.c)
host_c_test(NAME smbc.discovery SOURCE t_discovery.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
# the readers of the client itself with the sanitizers, which see what damaged data reads outside of a buffer
host_c_test(NAME smbc.damaged SOURCE t_damaged.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined
    OPTIONS -fsanitize=address,undefined -fno-sanitize=alignment -fno-omit-frame-pointer LIBS -fsanitize=address,undefined)
host_c_test(NAME smbc.workers SOURCE t_workers.c
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.ccm SOURCE t_ccm.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include)
host_c_test(NAME smbc.uio SOURCE t_uio.c SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/port/smb2_uio.c
    DEFINES _WINDOWS WIN32_LEAN_AND_MEAN SMB2_EXTERNAL_UIO __u_char_defined _SYS_SELECT_H __timeval_defined
    OPTIONS -O2 -w "SHELL:-include sys/types.h")
host_c_test(NAME smbc.cancel SOURCE t_cancel.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include/smb2 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/lib
    DEFINES _WINDOWS WIN32_LEAN_AND_MEAN SMB2_EXTERNAL_UIO STDC_HEADERS HAVE_STDINT_H HAVE_STDLIB_H HAVE_STRING_H HAVE_TIME_H
        __u_char_defined _SYS_SELECT_H __timeval_defined
    OPTIONS -w)

# The whole library as it is, over a socket pair
set(Smb2 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2)
file(GLOB Smb2Sources ${Smb2}/lib/*.c)
list(FILTER Smb2Sources EXCLUDE REGEX "aes_apple")
add_library(host_smb2 STATIC ${Smb2Sources})
target_include_directories(host_smb2 PUBLIC ${Smb2}/include ${Smb2}/include/smb2 ${Smb2}/lib)
target_compile_definitions(host_smb2 PUBLIC __LIBERNT__ _GNU_SOURCE STDC_HEADERS HAVE_ARPA_INET_H HAVE_DEV_URANDOM HAVE_ERRNO_H HAVE_FCNTL_H
    HAVE_INTTYPES_H HAVE_LINGER HAVE_NETDB_H HAVE_NETINET_IN_H HAVE_NETINET_TCP_H HAVE_POLL_H HAVE_SOCKADDR_STORAGE
    HAVE_STDINT_H HAVE_STDIO_H HAVE_STDLIB_H HAVE_STRING_H HAVE_SYS_IOCTL_H HAVE_SYS_SOCKET_H HAVE_SYS_STAT_H
    HAVE_SYS_TIME_H HAVE_SYS_TYPES_H HAVE_SYS_UIO_H HAVE_TIME_H HAVE_UNISTD_H "_U_=__attribute__((unused))")
target_compile_options(host_smb2 PRIVATE -std=gnu11 -g -w)
add_executable(smbc_break t_break.c)
target_compile_options(smbc_break PRIVATE -std=gnu11 -g -Wall "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_break PRIVATE host_smb2)
add_test(NAME smbc.break COMMAND smbc_break)
set_tests_properties(smbc.break PROPERTIES TIMEOUT 60)
add_executable(smbc_negotiate t_negotiate.c)
target_include_directories(smbc_negotiate PRIVATE ${LIBERNT_HOST_SOURCE_ROOT})
target_compile_options(smbc_negotiate PRIVATE -std=gnu11 -g -w "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_negotiate PRIVATE host_smb2)
add_test(NAME smbc.negotiate COMMAND smbc_negotiate)
set_tests_properties(smbc.negotiate PROPERTIES TIMEOUT 60)
add_executable(smbc_ntlm t_ntlm.c)
target_include_directories(smbc_ntlm PRIVATE ${LIBERNT_HOST_SOURCE_ROOT})
target_compile_options(smbc_ntlm PRIVATE -std=gnu11 -g -w "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_ntlm PRIVATE host_smb2)
add_test(NAME smbc.ntlm COMMAND smbc_ntlm)
add_executable(smbc_addresses t_addresses.c)
target_compile_options(smbc_addresses PRIVATE -std=gnu11 -g -w "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_addresses PRIVATE host_smb2)
add_test(NAME smbc.addresses COMMAND smbc_addresses)
add_executable(smbc_downgrade t_downgrade.c)
target_include_directories(smbc_downgrade PRIVATE ${LIBERNT_HOST_SOURCE_ROOT})
target_compile_options(smbc_downgrade PRIVATE -std=gnu11 -g -w "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_downgrade PRIVATE host_smb2)
add_test(NAME smbc.downgrade COMMAND smbc_downgrade)
set_tests_properties(smbc.downgrade PROPERTIES TIMEOUT 60)
add_executable(smbc_replies t_replies.c)
target_include_directories(smbc_replies PRIVATE ${LIBERNT_HOST_SOURCE_ROOT})
target_compile_options(smbc_replies PRIVATE -std=gnu11 -g -w "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_libraries(smbc_replies PRIVATE host_smb2)
add_test(NAME smbc.replies COMMAND smbc_replies)
set_tests_properties(smbc.replies PROPERTIES TIMEOUT 120)

# and once more with the sanitizers, which see what a bad reply reads or writes outside of a buffer
get_target_property(Smb2Definitions host_smb2 INTERFACE_COMPILE_DEFINITIONS)
set(Smb2Checked ${Smb2Sources})
list(FILTER Smb2Checked EXCLUDE REGEX "/libsmb2\\.c$")
add_executable(smbc_replies_checked t_replies.c ${Smb2Checked})
target_include_directories(smbc_replies_checked PRIVATE ${LIBERNT_HOST_SOURCE_ROOT} ${Smb2}/include ${Smb2}/include/smb2 ${Smb2}/lib)
target_compile_definitions(smbc_replies_checked PRIVATE ${Smb2Definitions})
target_compile_options(smbc_replies_checked PRIVATE -std=gnu11 -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment
    -fno-omit-frame-pointer "SHELL:-idirafter ${HOSTWDK_DIR}/include")
target_link_options(smbc_replies_checked PRIVATE -fsanitize=address,undefined)
add_test(NAME smbc.replies_checked COMMAND smbc_replies_checked)
set_tests_properties(smbc.replies_checked PROPERTIES TIMEOUT 300)
