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
    policy.c
    index.c
    power.c
    link.c
    readahead.c
    pipeline.c
    mappings.c
    smbc.h
    mappings.h
    mapping_control.h
    mapping_client.h
    mapping_record.h
    mapping_record_codec.h)

add_executable(smbc ${SOURCE} smbc.rc)
set_module_type(smbc win32cui)
target_compile_definitions(smbc PRIVATE _WINDOWS)
target_include_directories(smbc PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/libsmb2/include)
# resolve.c shares the LLMNR codec with the responder of the DNS resolver service (llmnr_core.h)
target_include_directories(smbc PRIVATE ${REACTOS_SOURCE_DIR}/base/services/dnsrslvr)
add_importlibs(smbc advapi32 msvcrt ws2_32 iphlpapi rpcrt4 secur32 smb2 kernel32 ntdll)

add_cd_file(TARGET smbc DESTINATION reactos/system32 FOR all)
add_registry_inf(smbc_reg.inf)

# Host unit test of the read-ahead detector and window: the state machine alone, no engine. Not shipped.
add_executable(smbc-readahead-test readahead-test.c readahead.c)
set_module_type(smbc-readahead-test win32cui)
add_importlibs(smbc-readahead-test msvcrt kernel32)

# Directory create / list / remove probe on a UNC share (round 2, E3). Not shipped; travels in the proof pouch.
add_executable(smbc-dirtest dirtest.c)
set_module_type(smbc-dirtest win32cui)
add_importlibs(smbc-dirtest shell32 msvcrt kernel32)
