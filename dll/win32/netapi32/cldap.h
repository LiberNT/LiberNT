/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Domain controller locator definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define DC_PING_NAME_SIZE 256
#define CLDAP_MAX_MESSAGE_ID 127

#define NETLOGON_NT_VERSION_5                   0x00000002
#define NETLOGON_NT_VERSION_5EX                 0x00000004
#define NETLOGON_NT_VERSION_WITH_CLOSEST_SITE   0x00000010
#define NETLOGON_NT_VERSION_GC                  0x80000000

#define LOGON_SAM_LOGON_RESPONSE_EX 23

typedef struct _DC_PING_REQUEST
{
    ULONG MessageId;
    ULONG NtVersion;
    PCSTR DomainName;
    PCSTR ComputerName;
    PCSTR DnsHostName;
    const GUID *DomainGuid;
} DC_PING_REQUEST, *PDC_PING_REQUEST;

typedef struct _DC_PING_REPLY
{
    ULONG Flags;
    GUID DomainGuid;
    CHAR ForestName[DC_PING_NAME_SIZE];
    CHAR DomainName[DC_PING_NAME_SIZE];
    CHAR HostName[DC_PING_NAME_SIZE];
    CHAR FlatDomainName[DC_PING_NAME_SIZE];
    CHAR FlatHostName[DC_PING_NAME_SIZE];
    CHAR UserName[DC_PING_NAME_SIZE];
    CHAR DcSiteName[DC_PING_NAME_SIZE];
    CHAR ClientSiteName[DC_PING_NAME_SIZE];
} DC_PING_REPLY, *PDC_PING_REPLY;

ULONG
CldapBuildPing(
    _In_ const DC_PING_REQUEST *Request,
    _Out_writes_bytes_(Size) PUCHAR Buffer,
    _In_ ULONG Size);

BOOL
CldapParsePing(
    _In_reads_bytes_(Size) const UCHAR *Buffer,
    _In_ ULONG Size,
    _Out_ PULONG MessageId,
    _Out_ PDC_PING_REPLY Reply);
