#[=[
PROJECT:     LiberNT SMB client engine
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the smbc engine
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

include_directories(${REACTOS_SOURCE_DIR}/drivers/filesystems/mrxsmb)

list(APPEND SOURCE
    service.c
    engine.c
    table.c
    connection.c
    session.h
    resolve.c
    engine_write.c
    cache.h
    held.c
    data.c
    durable.c
    locks.c
    snapshot.c
    snapshot.h
    names.c
    dfs.c
    engine_control.c
    engine_setinfo.c
    discovery.c
    discovery_core.h
    smbc_servers.c
    smbc_console.c
    servers.h
    creds.c
    credstore.c
    logon.c
    logon.h
    status.c
    status.h
    wait.c
    wait.h
    workers.c
    workers.h
    policy.c
    power.c
    link.c
    log.c
    readahead.c
    pipeline.c
    mappings.c
    letters.c
    letters.h
    smbc.h
    mappings.h
    mapping_control.h
    mapping_client.h
    mapping_record.h)

add_executable(smbc ${SOURCE} smbc.rc)
set_module_type(smbc win32cui)
target_compile_definitions(smbc PRIVATE _WINDOWS)
target_include_directories(smbc PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libsmb2/include)
# resolve.c shares the LLMNR codec with the responder of the DNS resolver service (llmnr_core.h)
target_include_directories(smbc PRIVATE ${REACTOS_SOURCE_DIR}/base/services/dnsrslvr)
add_importlibs(smbc advapi32 msvcrt ws2_32 iphlpapi rpcrt4 secur32 smb2 kernel32 ntdll)

add_cd_file(TARGET smbc DESTINATION reactos/system32 FOR all)
add_registry_inf(smbc_reg.inf)
