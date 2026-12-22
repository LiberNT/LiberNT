#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the SMB client engine host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

set(SmbIncludes ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/mrxsmb
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include)
host_c_test(NAME smbc.account SOURCE t_account.c)
host_c_test(NAME smbc.log SOURCE t_log.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.status SOURCE t_status.c)
# winsock2.h declares these itself; the C library of the host must not
host_c_test(NAME smbc.wait SOURCE t_wait.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.channel SOURCE t_channel.c COMPONENT mrxsmb)
host_c_test(NAME smbc.rdbss SOURCE t_rdbss.c COMPONENT rdbsslib)
host_c_test(NAME smbc.write SOURCE t_write.c COMPONENT mrxsmb)
host_c_test(NAME smbc.volume SOURCE t_volume.c COMPONENT mrxsmb)
host_c_test(NAME smbc.engine SOURCE t_engine.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.logon SOURCE t_logon.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.provider SOURCE t_provider.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/base/services/smbc ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.shares SOURCE t_shares.c INCLUDES ${SmbIncludes}
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.letters SOURCE t_letters.c INCLUDES ${SmbIncludes} DEFINES UNICODE _UNICODE)
host_c_test(NAME smbc.mappings SOURCE t_mappings.c INCLUDES ${SmbIncludes}
    DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.readahead SOURCE t_readahead.c)
host_c_test(NAME smbc.llmnr SOURCE t_llmnr.c)
host_c_test(NAME smbc.discovery SOURCE t_discovery.c INCLUDES ${SmbIncludes}
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.workers SOURCE t_workers.c
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME smbc.ccm SOURCE t_ccm.c INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/libsmb2/include)
