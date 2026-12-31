/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Join and leave an Active Directory domain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dsgetdc.h>
#include <lmapibuf.h>
#include <windns.h>
#include <strsafe.h>
#include "joindomain.h"

#define JOIN_READONLY 0x00000800
#define UNJOIN_FLAGS (NETSETUP_ACCT_DELETE | NETSETUP_JOIN_DC_ACCOUNT | NETSETUP_IGNORE_UNSUPPORTED_FLAGS)
#define INVALID_WORKGROUP_CHARS L"\"/\\[]:|<>+=;,?*"

WINE_DEFAULT_DEBUG_CHANNEL(wkssvc);

static SRWLOCK JoinLock = SRWLOCK_INIT;

static
NET_API_STATUS
LocateController(
    _In_ PCWSTR DomainName,
    _Out_writes_z_(DIRECTORY_NAME_LENGTH) PWSTR Controller)
{
    PDOMAIN_CONTROLLER_INFOW Info;
    NET_API_STATUS Error;
    PCWSTR Name;

    Error = DsGetDcNameW(NULL, DomainName, NULL, NULL,
                         DS_DIRECTORY_SERVICE_REQUIRED | DS_WRITABLE_REQUIRED | DS_RETURN_DNS_NAME, &Info);
    if (Error != NERR_Success)
        return Error;
    Name = Info->DomainControllerName;
    if (!wcsncmp(Name, L"\\\\", 2))
        Name += 2;
    if (FAILED(StringCchCopyW(Controller, DIRECTORY_NAME_LENGTH, Name)))
        Error = ERROR_BUFFER_OVERFLOW;
    NetApiBufferFree(Info);
    return Error;
}

static
NET_API_STATUS
QueryComputerName(
    _In_ COMPUTER_NAME_FORMAT Format,
    _Out_writes_z_(DIRECTORY_NAME_LENGTH) PWSTR Name)
{
    ULONG Length = DIRECTORY_NAME_LENGTH;

    return GetComputerNameExW(Format, Name, &Length) ? NERR_Success : GetLastError();
}

static
NET_API_STATUS
GeneratePassword(
    _Out_writes_z_(MACHINE_PASSWORD_LENGTH + 1) PWSTR Password)
{
    ULONG Count = 0, Index;
    UCHAR Random[64];

    while (Count < MACHINE_PASSWORD_LENGTH)
    {
        if (!RtlGenRandom(Random, sizeof(Random)))
            return ERROR_GEN_FAILURE;
        for (Index = 0; Index < sizeof(Random) && Count < MACHINE_PASSWORD_LENGTH; Index++)
        {
            UCHAR Character = Random[Index] & 0x7f;

            if (Character > ' ' && Character <= 'z' && Character != '"')
                Password[Count++] = Character;
        }
    }
    Password[Count] = UNICODE_NULL;
    SecureZeroMemory(Random, sizeof(Random));
    return NERR_Success;
}

static
NET_API_STATUS
CheckJoinOptions(
    _In_ ULONG Options)
{
    if ((Options & NETSETUP_MACHINE_PWD_PASSED) && !(Options & NETSETUP_JOIN_UNSECURE))
        return ERROR_INVALID_PARAMETER;
    if ((Options & JOIN_READONLY) &&
        (!(Options & NETSETUP_MACHINE_PWD_PASSED) || (Options & NETSETUP_ACCT_CREATE)))
    {
        return ERROR_INVALID_PARAMETER;
    }
    return NERR_Success;
}

static
NET_API_STATUS
SplitDomainName(
    _In_ PCWSTR Name,
    _Out_writes_z_(DIRECTORY_NAME_LENGTH) PWSTR DomainName,
    _Out_writes_z_(DIRECTORY_NAME_LENGTH) PWSTR Controller)
{
    WCHAR ComputerName[DIRECTORY_NAME_LENGTH];
    PCWSTR Separator = wcschr(Name, L'\\');
    SIZE_T Length = Separator ? (SIZE_T)(Separator - Name) : wcslen(Name);
    NET_API_STATUS Error;
    DNS_STATUS Status;

    Controller[0] = UNICODE_NULL;
    if (Length == 0 || Length >= DIRECTORY_NAME_LENGTH)
        return ERROR_INVALID_NAME;
    if (FAILED(StringCchCopyNW(DomainName, DIRECTORY_NAME_LENGTH, Name, Length)) ||
        (Separator && FAILED(StringCchCopyW(Controller, DIRECTORY_NAME_LENGTH, Separator + 1))))
    {
        return ERROR_INVALID_NAME;
    }

    Status = DnsValidateName_W(DomainName, DnsNameDomain);
    if (Status == ERROR_INVALID_NAME || Status == DNS_ERROR_INVALID_NAME_CHAR)
        return Status;

    Error = QueryComputerName(ComputerNameNetBIOS, ComputerName);
    if (Error == NERR_Success && !_wcsicmp(ComputerName, DomainName))
        Error = ERROR_INVALID_DOMAINNAME;
    return Error;
}

static
NET_API_STATUS
JoinDirectory(
    _In_ LSA_HANDLE Policy,
    _In_ const POLICY_DNS_DOMAIN_INFO *Current,
    _In_ PDIRECTORY_SESSION Session,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_ ULONG Options)
{
    BOOL NewName = (Options & NETSETUP_JOIN_WITH_NEW_NAME) != 0;
    WCHAR HostName[DIRECTORY_NAME_LENGTH];
    POLICY_DNS_DOMAIN_INFO New = { { 0 } };
    DIRECTORY_ACCOUNT Account;
    DIRECTORY_DOMAIN Domain;
    NET_API_STATUS Error;

    Error = QueryDirectoryDomain(Session, &Domain);
    if (Error == NERR_Success)
        Error = QueryComputerName(NewName ? ComputerNamePhysicalNetBIOS : ComputerNameNetBIOS, Account.FlatName);
    if (Error == NERR_Success)
        Error = QueryComputerName(NewName ? ComputerNamePhysicalDnsHostname : ComputerNameDnsHostname, HostName);
    if (Error == NERR_Success &&
        FAILED(StringCchPrintfW(Account.DnsName, ARRAYSIZE(Account.DnsName), L"%s.%s", HostName, Domain.DnsName)))
    {
        Error = ERROR_BUFFER_OVERFLOW;
    }
    if (Error == NERR_Success)
        Error = GeneratePassword(Account.Password);
    if (Error == NERR_Success)
        Error = SetDirectoryAccount(Session, &Account, OrganizationalUnit, Options);
    if (Error == NERR_Success)
    {
        RtlInitUnicodeString(&New.Name, Domain.FlatName);
        RtlInitUnicodeString(&New.DnsDomainName, Domain.DnsName);
        RtlInitUnicodeString(&New.DnsForestName, Domain.ForestName);
        New.DomainGuid = Domain.Guid;
        New.Sid = &Domain.Sid;
        Error = SetJoinedDomain(Policy, Current, &New, Account.Password);
    }
    SecureZeroMemory(&Account, sizeof(Account));
    return Error;
}

static
NET_API_STATUS
JoinLocated(
    _In_ LSA_HANDLE Policy,
    _In_ const POLICY_DNS_DOMAIN_INFO *Current,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _In_ ULONG Options)
{
    WCHAR DomainName[DIRECTORY_NAME_LENGTH], Controller[DIRECTORY_NAME_LENGTH];
    PDIRECTORY_SESSION Session;
    NET_API_STATUS Error;

    Error = SplitDomainName(Name, DomainName, Controller);
    if (Error == NERR_Success)
        Error = CheckJoinOptions(Options);
    if (Error == NERR_Success && !Controller[0])
        Error = LocateController(DomainName, Controller);
    if (Error != NERR_Success)
        return Error;

    /* TODO: Join with an existing machine password or read-only controller, which needs the Netlogon protocol */
    if (Options & (NETSETUP_JOIN_UNSECURE | NETSETUP_WIN9X_UPGRADE))
        return ERROR_NOT_SUPPORTED;

    Error = OpenDirectory(Controller, DomainName, AccountName, Password, &Session);
    if (Error != NERR_Success)
        return Error;
    Error = JoinDirectory(Policy, Current, Session, OrganizationalUnit, Options);
    CloseDirectory(Session);
    return Error;
}

NET_API_STATUS
JoinDomain(
    _In_ PCWSTR DomainName,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _In_ ULONG Options)
{
    PPOLICY_DNS_DOMAIN_INFO Current;
    NET_API_STATUS Error;
    LSA_HANDLE Policy;

    if (!TryAcquireSRWLockExclusive(&JoinLock))
        return RPC_S_CALL_IN_PROGRESS;
    Error = OpenJoinPolicy(&Policy);
    if (Error == NERR_Success)
    {
        Error = QueryJoinedDomain(Policy, &Current);
        if (Error == NERR_Success)
        {
            if (Current->Sid && !(Options & NETSETUP_DOMAIN_JOIN_IF_JOINED))
                Error = NERR_SetupAlreadyJoined;
            else
                Error = JoinLocated(Policy, Current, DomainName, OrganizationalUnit, AccountName, Password, Options);
            LsaFreeMemory(Current);
        }
        LsaClose(Policy);
    }
    ReleaseSRWLockExclusive(&JoinLock);
    TRACE("%s: %lu\n", debugstr_w(DomainName), Error);
    return Error;
}

static
BOOL
IsWorkgroupName(
    _In_ PCWSTR Name)
{
    WCHAR ComputerName[DIRECTORY_NAME_LENGTH];
    SIZE_T Length = wcslen(Name);

    return Length > 0 && Length <= MAX_COMPUTERNAME_LENGTH && !wcspbrk(Name, INVALID_WORKGROUP_CHARS) &&
           (QueryComputerName(ComputerNameNetBIOS, ComputerName) != NERR_Success || _wcsicmp(ComputerName, Name));
}

NET_API_STATUS
JoinWorkgroup(
    _In_ PCWSTR WorkgroupName)
{
    POLICY_DNS_DOMAIN_INFO New = { { 0 } };
    PPOLICY_DNS_DOMAIN_INFO Current;
    NET_API_STATUS Error;
    LSA_HANDLE Policy;

    if (!TryAcquireSRWLockExclusive(&JoinLock))
        return RPC_S_CALL_IN_PROGRESS;
    Error = OpenJoinPolicy(&Policy);
    if (Error == NERR_Success)
    {
        Error = QueryJoinedDomain(Policy, &Current);
        if (Error == NERR_Success)
        {
            RtlInitUnicodeString(&New.Name, WorkgroupName);
            if (Current->Sid)
                Error = NERR_SetupAlreadyJoined;
            else if (!IsWorkgroupName(WorkgroupName))
                Error = NERR_InvalidWorkgroupName;
            else
                Error = LsaNtStatusToWinError(LsaSetInformationPolicy(Policy, PolicyDnsDomainInformation, &New));
            LsaFreeMemory(Current);
        }
        LsaClose(Policy);
    }
    ReleaseSRWLockExclusive(&JoinLock);
    return Error;
}

static
NET_API_STATUS
DisableAccount(
    _In_ const POLICY_DNS_DOMAIN_INFO *Current,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password)
{
    WCHAR DomainName[DIRECTORY_NAME_LENGTH], Controller[DIRECTORY_NAME_LENGTH], FlatName[DIRECTORY_NAME_LENGTH];
    PDIRECTORY_SESSION Session;
    NET_API_STATUS Error;

    if (FAILED(StringCchCopyNW(DomainName, ARRAYSIZE(DomainName), Current->DnsDomainName.Buffer,
                               Current->DnsDomainName.Length / sizeof(WCHAR))))
    {
        return ERROR_BUFFER_OVERFLOW;
    }
    Error = QueryComputerName(ComputerNameNetBIOS, FlatName);
    if (Error == NERR_Success)
        Error = LocateController(DomainName, Controller);
    if (Error == NERR_Success)
        Error = OpenDirectory(Controller, DomainName, AccountName, Password, &Session);
    if (Error != NERR_Success)
        return Error == ERROR_LOGON_FAILURE ? ERROR_ACCESS_DENIED : Error;
    Error = DisableDirectoryAccount(Session, FlatName);
    CloseDirectory(Session);
    return Error;
}

NET_API_STATUS
UnjoinDomain(
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _In_ ULONG Options)
{
    POLICY_DNS_DOMAIN_INFO New = { { 0 } };
    PPOLICY_DNS_DOMAIN_INFO Current;
    NET_API_STATUS Error;
    LSA_HANDLE Policy;

    if (!TryAcquireSRWLockExclusive(&JoinLock))
        return RPC_S_CALL_IN_PROGRESS;
    Error = OpenJoinPolicy(&Policy);
    if (Error == NERR_Success)
    {
        Error = QueryJoinedDomain(Policy, &Current);
        if (Error == NERR_Success)
        {
            if (!Current->Sid)
                Error = NERR_SetupNotJoined;
            else if ((Options & ~UNJOIN_FLAGS) && !(Options & NETSETUP_IGNORE_UNSUPPORTED_FLAGS))
                Error = ERROR_INVALID_FLAGS;
            else if (Options & NETSETUP_ACCT_DELETE)
                Error = DisableAccount(Current, AccountName, Password);
            if (Error == NERR_Success)
            {
                New.Name = Current->Name;
                Error = SetJoinedDomain(Policy, Current, &New, NULL);
            }
            LsaFreeMemory(Current);
        }
        LsaClose(Policy);
    }
    ReleaseSRWLockExclusive(&JoinLock);
    return Error;
}
