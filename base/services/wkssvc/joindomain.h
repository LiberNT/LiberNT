/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Join and leave an Active Directory domain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/joinpassword.h>

#define MACHINE_PASSWORD_LENGTH 120
#define DIRECTORY_NAME_LENGTH 256

typedef struct _DIRECTORY_DOMAIN
{
    WCHAR FlatName[DIRECTORY_NAME_LENGTH];
    WCHAR DnsName[DIRECTORY_NAME_LENGTH];
    WCHAR ForestName[DIRECTORY_NAME_LENGTH];
    GUID Guid;
    union
    {
        SID Sid;
        UCHAR SidBuffer[SECURITY_MAX_SID_SIZE];
    };
} DIRECTORY_DOMAIN, *PDIRECTORY_DOMAIN;

typedef struct _DIRECTORY_ACCOUNT
{
    WCHAR FlatName[DIRECTORY_NAME_LENGTH];
    WCHAR DnsName[DIRECTORY_NAME_LENGTH];
    WCHAR Password[MACHINE_PASSWORD_LENGTH + 1];
} DIRECTORY_ACCOUNT, *PDIRECTORY_ACCOUNT;

typedef struct _DIRECTORY_SESSION *PDIRECTORY_SESSION;

/* directory.c */

NET_API_STATUS
OpenDirectory(
    _In_ PCWSTR Controller,
    _In_ PCWSTR DomainName,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _Outptr_ PDIRECTORY_SESSION *Session);

VOID
CloseDirectory(
    _In_ PDIRECTORY_SESSION Session);

NET_API_STATUS
QueryDirectoryDomain(
    _In_ PDIRECTORY_SESSION Session,
    _Out_ PDIRECTORY_DOMAIN Domain);

NET_API_STATUS
SetDirectoryAccount(
    _In_ PDIRECTORY_SESSION Session,
    _In_ const DIRECTORY_ACCOUNT *Account,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_ ULONG Options);

NET_API_STATUS
DisableDirectoryAccount(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR FlatName);

/* joindomain.c */

NET_API_STATUS
JoinDomain(
    _In_ PCWSTR DomainName,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _In_ ULONG Options);

NET_API_STATUS
JoinWorkgroup(
    _In_ PCWSTR WorkgroupName);

NET_API_STATUS
UnjoinDomain(
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _In_ ULONG Options);

/* joinpassword.c */

NET_API_STATUS
DecryptJoinPassword(
    _In_ handle_t Binding,
    _In_ const JOINPR_ENCRYPTED_USER_PASSWORD *Encrypted,
    _Out_writes_z_(JOIN_MAX_PASSWORD_LENGTH) PWSTR Password);

/* machinestate.c */

NET_API_STATUS
QueryJoinedDomain(
    _In_ LSA_HANDLE Policy,
    _Outptr_ PPOLICY_DNS_DOMAIN_INFO *Domain);

NET_API_STATUS
OpenJoinPolicy(
    _Out_ PLSA_HANDLE Policy);

NET_API_STATUS
SetJoinedDomain(
    _In_ LSA_HANDLE Policy,
    _In_ const POLICY_DNS_DOMAIN_INFO *Current,
    _In_ const POLICY_DNS_DOMAIN_INFO *New,
    _In_opt_ PCWSTR MachinePassword);
