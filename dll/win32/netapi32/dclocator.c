/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find a domain controller through DNS and LDAP pings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "netapi32.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#include <dsgetdc.h>
#include "cldap.h"
#include "dclocator.h"

#define DC_LDAP_PORT            389
#define DC_PING_INTERVAL        400
#define DC_PING_TIMEOUT         15000
#define DC_CACHE_LIFETIME       900000
#define DC_PACKET_SIZE          4096
#define DC_MAX_TARGETS          64
#define DC_ADDRESS_LENGTH       64

#define DC_KNOWN_FLAGS ( \
    DSGETDC_VALID_FLAGS | \
    DS_TRY_NEXTCLOSEST_SITE | \
    DS_DIRECTORY_SERVICE_6_REQUIRED | \
    DS_WEB_SERVICE_REQUIRED | \
    DS_DIRECTORY_SERVICE_8_REQUIRED | \
    DS_DIRECTORY_SERVICE_9_REQUIRED | \
    DS_DIRECTORY_SERVICE_10_REQUIRED | \
    DS_DIRECTORY_SERVICE_13_REQUIRED)

C_ASSERT(DC_MAX_TARGETS <= CLDAP_MAX_MESSAGE_ID);

typedef struct _DC_TARGET
{
    SOCKADDR_STORAGE Address;
    INT AddressLength;
    BOOL Answered;
} DC_TARGET, *PDC_TARGET;

typedef struct _DC_RESULT
{
    DC_PING_REPLY Reply;
    WCHAR Address[DC_ADDRESS_LENGTH];
} DC_RESULT, *PDC_RESULT;

typedef struct _DC_CACHE_ENTRY
{
    LIST_ENTRY ListEntry;
    ULONG Kind;
    ULONGLONG Time;
    DC_RESULT Result;
} DC_CACHE_ENTRY, *PDC_CACHE_ENTRY;

typedef struct _DC_SEARCH
{
    CHAR DomainName[DC_PING_NAME_SIZE];
    CHAR SiteName[DC_PING_NAME_SIZE];
    const GUID *DomainGuid;
    ULONG Flags;
} DC_SEARCH, *PDC_SEARCH;

static LIST_ENTRY CacheListHead = { &CacheListHead, &CacheListHead };
static RTL_SRWLOCK CacheLock = RTL_SRWLOCK_INIT;

static
BOOL
IsFlatName(
    _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);

    return Length != 0 && Length <= NETBIOS_NAME_LEN - 1 && wcspbrk(Name, L"\"/\\[]:|<>+=;,?* ") == NULL;
}

static
DWORD
CheckDnsName(
    _In_ PCWSTR Name)
{
    DNS_STATUS Status = DnsValidateName_W(Name, DnsNameDomain);

    return Status == DNS_ERROR_NON_RFC_NAME || Status == DNS_ERROR_NUMERIC_NAME ? ERROR_SUCCESS : Status;
}

static
DWORD
CheckFlags(
    _In_ ULONG Flags)
{
    ULONG Role = Flags & (DS_PDC_REQUIRED | DS_GC_SERVER_REQUIRED | DS_KDC_REQUIRED);

    if ((Flags & ~DC_KNOWN_FLAGS) != 0 || (Role & (Role - 1)) != 0)
        return ERROR_INVALID_FLAGS;
    if ((Flags & (DS_IS_FLAT_NAME | DS_IS_DNS_NAME)) == (DS_IS_FLAT_NAME | DS_IS_DNS_NAME))
        return ERROR_INVALID_FLAGS;
    if ((Flags & (DS_RETURN_DNS_NAME | DS_RETURN_FLAT_NAME)) == (DS_RETURN_DNS_NAME | DS_RETURN_FLAT_NAME))
        return ERROR_INVALID_FLAGS;
    return ERROR_SUCCESS;
}

static
BOOL
HasRequiredRoles(
    _In_ ULONG DcFlags,
    _In_ ULONG Flags)
{
    static const struct
    {
        ULONG Required;
        ULONG AnyOf;
    } Roles[] =
    {
        { DS_PDC_REQUIRED, DS_PDC_FLAG },
        { DS_GC_SERVER_REQUIRED, DS_GC_FLAG },
        { DS_KDC_REQUIRED, DS_KDC_FLAG },
        { DS_TIMESERV_REQUIRED, DS_TIMESERV_FLAG },
        { DS_WRITABLE_REQUIRED, DS_WRITABLE_FLAG },
        { DS_DIRECTORY_SERVICE_REQUIRED, DS_DS_FLAG },
        { DS_DIRECTORY_SERVICE_6_REQUIRED, DS_SELECT_SECRET_DOMAIN_6_FLAG | DS_FULL_SECRET_DOMAIN_6_FLAG },
        { DS_WEB_SERVICE_REQUIRED, DS_WS_FLAG },
        { DS_DIRECTORY_SERVICE_8_REQUIRED, DS_DS_8_FLAG },
        { DS_DIRECTORY_SERVICE_9_REQUIRED, DS_DS_9_FLAG },
        { DS_DIRECTORY_SERVICE_10_REQUIRED, DS_DS_10_FLAG },
        { DS_DIRECTORY_SERVICE_13_REQUIRED, DS_DS_13_FLAG },
    };
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Roles); i++)
    {
        if ((Flags & Roles[i].Required) != 0 && (DcFlags & Roles[i].AnyOf) == 0)
            return FALSE;
    }
    return TRUE;
}

static
BOOL
CopyToUtf8(
    _In_ PCWSTR Source,
    _Out_writes_(DC_PING_NAME_SIZE) PSTR Target)
{
    return WideCharToMultiByte(CP_UTF8, 0, Source, -1, Target, DC_PING_NAME_SIZE, NULL, NULL) != 0;
}

static
DWORD
QueryServiceRecords(
    _In_ const DC_SEARCH *Search,
    _In_ PCSTR SiteName,
    _Outptr_ PDNS_RECORD *Records)
{
    WCHAR Name[4 * DC_PING_NAME_SIZE], Domain[DC_PING_NAME_SIZE], Site[DC_PING_NAME_SIZE];
    PCWSTR Service = L"_ldap", Role = L"dc._msdcs.";
    BOOL UseSite;

    if (Search->Flags & DS_ONLY_LDAP_NEEDED)
    {
        Role = L"";
        if (Search->Flags & DS_GC_SERVER_REQUIRED)
            Service = L"_gc";
    }
    else if (Search->Flags & DS_PDC_REQUIRED)
    {
        Role = L"pdc._msdcs.";
    }
    else if (Search->Flags & DS_GC_SERVER_REQUIRED)
    {
        Role = L"gc._msdcs.";
    }
    else if (Search->Flags & DS_KDC_REQUIRED)
    {
        Service = L"_kerberos";
    }

    MultiByteToWideChar(CP_UTF8, 0, Search->DomainName, -1, Domain, ARRAY_SIZE(Domain));
    MultiByteToWideChar(CP_UTF8, 0, SiteName, -1, Site, ARRAY_SIZE(Site));
    UseSite = Site[0] && !(Search->Flags & DS_PDC_REQUIRED);
    swprintf(Name,
             ARRAY_SIZE(Name),
             L"%s._tcp.%s%s%s%s",
             Service,
             UseSite ? Site : L"",
             UseSite ? L"._sites." : L"",
             Role,
             Domain);

    return DnsQuery_W(Name,
                      DNS_TYPE_SRV,
                      (Search->Flags & DS_FORCE_REDISCOVERY) ? DNS_QUERY_BYPASS_CACHE : DNS_QUERY_STANDARD,
                      NULL,
                      Records,
                      NULL);
}

static
PDNS_RECORD
TakeNextRecord(
    _Inout_updates_(Count) PDNS_RECORD *Records,
    _In_ ULONG Count,
    _Inout_ PULONG Seed)
{
    PDNS_RECORD Record;
    ULONG i, Best = Count, TotalWeight = 0, Pick;
    WORD Priority = MAXWORD;

    for (i = 0; i < Count; i++)
    {
        if (!Records[i] || Records[i]->Data.SRV.wPriority > Priority)
            continue;
        if (Best == Count || Records[i]->Data.SRV.wPriority < Priority)
        {
            Priority = Records[i]->Data.SRV.wPriority;
            Best = i;
            TotalWeight = 0;
        }
        TotalWeight += Records[i]->Data.SRV.wWeight;
    }
    if (Best == Count)
        return NULL;

    Pick = TotalWeight ? RtlUniform(Seed) % TotalWeight : 0;
    for (i = Best; TotalWeight && i < Count; i++)
    {
        if (!Records[i] || Records[i]->Data.SRV.wPriority != Priority)
            continue;
        if (Pick < Records[i]->Data.SRV.wWeight)
        {
            Best = i;
            break;
        }
        Pick -= Records[i]->Data.SRV.wWeight;
    }

    Record = Records[Best];
    Records[Best] = NULL;
    return Record;
}

static
ULONG
ResolveTargets(
    _In_ PDNS_RECORD Records,
    _Out_writes_to_(DC_MAX_TARGETS, return) PDC_TARGET Targets)
{
    PDNS_RECORD Services[DC_MAX_TARGETS], Record;
    ADDRINFOW Hints = { 0 }, *Addresses, *Address;
    ULONG ServiceCount = 0, Count = 0, Seed = GetTickCount();

    for (Record = Records; Record && ServiceCount < DC_MAX_TARGETS; Record = Record->pNext)
    {
        if (Record->wType == DNS_TYPE_SRV)
            Services[ServiceCount++] = Record;
    }

    Hints.ai_family = AF_UNSPEC;
    Hints.ai_socktype = SOCK_DGRAM;
    while (Count < DC_MAX_TARGETS && (Record = TakeNextRecord(Services, ServiceCount, &Seed)) != NULL)
    {
        if (GetAddrInfoW((PCWSTR)Record->Data.SRV.pNameTarget, NULL, &Hints, &Addresses))
            continue;
        for (Address = Addresses; Address && Count < DC_MAX_TARGETS; Address = Address->ai_next)
        {
            if (Address->ai_family != AF_INET && Address->ai_family != AF_INET6)
                continue;
            ZeroMemory(&Targets[Count], sizeof(Targets[Count]));
            CopyMemory(&Targets[Count].Address, Address->ai_addr, Address->ai_addrlen);
            Targets[Count].AddressLength = (INT)Address->ai_addrlen;
            SS_PORT(&Targets[Count].Address) = htons(DC_LDAP_PORT);
            Count++;
        }
        FreeAddrInfoW(Addresses);
    }
    return Count;
}

static
VOID
SendPing(
    _In_ SOCKET Socket,
    _In_ const DC_SEARCH *Search,
    _In_ const DC_TARGET *Target,
    _In_ ULONG MessageId)
{
    WCHAR Name[DC_PING_NAME_SIZE];
    CHAR ComputerName[DC_PING_NAME_SIZE] = "", DnsHostName[DC_PING_NAME_SIZE] = "";
    UCHAR Packet[DC_PACKET_SIZE];
    DC_PING_REQUEST Request;
    DWORD Length;

    Length = ARRAY_SIZE(Name);
    if (GetComputerNameExW(ComputerNameNetBIOS, Name, &Length))
        CopyToUtf8(Name, ComputerName);
    Length = ARRAY_SIZE(Name);
    if (GetComputerNameExW(ComputerNameDnsFullyQualified, Name, &Length))
        CopyToUtf8(Name, DnsHostName);

    Request.MessageId = MessageId;
    Request.NtVersion = NETLOGON_NT_VERSION_5 | NETLOGON_NT_VERSION_5EX | NETLOGON_NT_VERSION_WITH_CLOSEST_SITE;
    if (Search->Flags & DS_GC_SERVER_REQUIRED)
        Request.NtVersion |= NETLOGON_NT_VERSION_GC;
    Request.DomainName = Search->DomainName;
    Request.ComputerName = ComputerName;
    Request.DnsHostName = DnsHostName;
    Request.DomainGuid = Search->DomainGuid;

    Length = CldapBuildPing(&Request, Packet, sizeof(Packet));
    if (Length)
        sendto(Socket, (const char *)Packet, Length, 0, (const SOCKADDR *)&Target->Address, Target->AddressLength);
}

static
BOOL
IsTargetAddress(
    _In_ const DC_TARGET *Target,
    _In_ const SOCKADDR_STORAGE *Address)
{
    if (Target->Address.ss_family != Address->ss_family || SS_PORT(&Target->Address) != SS_PORT(Address))
        return FALSE;
    if (Address->ss_family == AF_INET)
    {
        return ((const SOCKADDR_IN *)&Target->Address)->sin_addr.s_addr ==
               ((const SOCKADDR_IN *)Address)->sin_addr.s_addr;
    }
    return !memcmp(&((const SOCKADDR_IN6 *)&Target->Address)->sin6_addr,
                   &((const SOCKADDR_IN6 *)Address)->sin6_addr,
                   sizeof(IN6_ADDR));
}

static
BOOL
ReceiveReply(
    _In_ SOCKET Socket,
    _In_ const DC_SEARCH *Search,
    _Inout_updates_(Sent) PDC_TARGET Targets,
    _In_ ULONG Sent,
    _Inout_ PULONG Answers,
    _Out_ PDC_RESULT Result)
{
    UCHAR Packet[DC_PACKET_SIZE];
    SOCKADDR_STORAGE From;
    INT FromLength = sizeof(From), Length;
    ULONG MessageId;
    PDC_TARGET Target;
    BOOL SameDomain;

    Length = recvfrom(Socket, (char *)Packet, sizeof(Packet), 0, (SOCKADDR *)&From, &FromLength);
    if (Length <= 0)
        return FALSE;

    if (!CldapParsePing(Packet, Length, &MessageId, &Result->Reply) && MessageId == 0)
        return FALSE;
    if (MessageId == 0 || MessageId > Sent)
        return FALSE;
    Target = &Targets[MessageId - 1];
    if (Target->Answered || !IsTargetAddress(Target, &From))
        return FALSE;
    Target->Answered = TRUE;
    (*Answers)++;

    SameDomain = !_stricmp(Result->Reply.DomainName, Search->DomainName) ||
                 (Search->DomainGuid && IsEqualGUID(Search->DomainGuid, &Result->Reply.DomainGuid));
    if (!SameDomain || !Result->Reply.HostName[0] || !HasRequiredRoles(Result->Reply.Flags, Search->Flags))
        return FALSE;
    if (Search->SiteName[0] && _stricmp(Result->Reply.DcSiteName, Search->SiteName))
        return FALSE;

    if (From.ss_family == AF_INET)
        InetNtopW(AF_INET, &((SOCKADDR_IN *)&From)->sin_addr, Result->Address, ARRAY_SIZE(Result->Address));
    else
        InetNtopW(AF_INET6, &((SOCKADDR_IN6 *)&From)->sin6_addr, Result->Address, ARRAY_SIZE(Result->Address));
    return TRUE;
}

static
BOOL
PingTargets(
    _In_ const DC_SEARCH *Search,
    _Inout_updates_(Count) PDC_TARGET Targets,
    _In_ ULONG Count,
    _Out_ PDC_RESULT Result)
{
    SOCKET Sockets[2];
    ULONGLONG Start = GetTickCount64(), Now = Start, NextSend = Start, Wait;
    ULONG Sent = 0, Answers = 0, i;
    struct timeval Timeout;
    BOOL Found = FALSE;
    fd_set Readable;

    Sockets[0] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sockets[1] = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);

    while (!Found && Answers < Count && Now - Start < DC_PING_TIMEOUT)
    {
        if (Sent < Count && Now >= NextSend)
        {
            SOCKET Socket = Sockets[Targets[Sent].Address.ss_family == AF_INET6];

            if (Socket != INVALID_SOCKET)
                SendPing(Socket, Search, &Targets[Sent], Sent + 1);
            Sent++;
            NextSend = Now + DC_PING_INTERVAL;
        }

        Wait = Start + DC_PING_TIMEOUT - Now;
        if (Sent < Count)
            Wait = min(Wait, NextSend - Now);
        Timeout.tv_sec = (long)(Wait / 1000);
        Timeout.tv_usec = (long)(Wait % 1000) * 1000;

        FD_ZERO(&Readable);
        for (i = 0; i < ARRAY_SIZE(Sockets); i++)
        {
            if (Sockets[i] != INVALID_SOCKET)
                FD_SET(Sockets[i], &Readable);
        }
        if (Readable.fd_count == 0)
            break;

        if (select(0, &Readable, NULL, NULL, &Timeout) > 0)
        {
            for (i = 0; i < ARRAY_SIZE(Sockets) && !Found; i++)
            {
                if (Sockets[i] != INVALID_SOCKET && FD_ISSET(Sockets[i], &Readable))
                    Found = ReceiveReply(Sockets[i], Search, Targets, Sent, &Answers, Result);
            }
        }
        Now = GetTickCount64();
    }

    for (i = 0; i < ARRAY_SIZE(Sockets); i++)
    {
        if (Sockets[i] != INVALID_SOCKET)
            closesocket(Sockets[i]);
    }
    return Found;
}

static
DWORD
FindInSite(
    _In_ const DC_SEARCH *Search,
    _In_ PCSTR SiteName,
    _Out_ PDC_RESULT Result)
{
    PDNS_RECORD Records = NULL;
    PDC_TARGET Targets;
    ULONG Count;
    BOOL Found;

    if (QueryServiceRecords(Search, SiteName, &Records) != ERROR_SUCCESS)
        return ERROR_NO_SUCH_DOMAIN;

    Targets = HeapAlloc(GetProcessHeap(), 0, DC_MAX_TARGETS * sizeof(*Targets));
    if (!Targets)
    {
        DnsRecordListFree(Records, DnsFreeRecordList);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Count = ResolveTargets(Records, Targets);
    DnsRecordListFree(Records, DnsFreeRecordList);

    Found = PingTargets(Search, Targets, Count, Result);
    HeapFree(GetProcessHeap(), 0, Targets);
    return Found ? ERROR_SUCCESS : ERROR_NO_SUCH_DOMAIN;
}

static
BOOL
FindInCache(
    _In_ const DC_SEARCH *Search,
    _In_ BOOL FlatName,
    _In_ ULONG Kind,
    _Out_ PDC_RESULT Result)
{
    PLIST_ENTRY ListEntry;
    BOOL Found = FALSE;

    if (Search->Flags & DS_FORCE_REDISCOVERY)
        return FALSE;

    RtlAcquireSRWLockShared(&CacheLock);
    for (ListEntry = CacheListHead.Flink; ListEntry != &CacheListHead && !Found; ListEntry = ListEntry->Flink)
    {
        PDC_CACHE_ENTRY Entry = CONTAINING_RECORD(ListEntry, DC_CACHE_ENTRY, ListEntry);
        const DC_PING_REPLY *Reply = &Entry->Result.Reply;

        if (Entry->Kind != Kind || GetTickCount64() - Entry->Time >= DC_CACHE_LIFETIME)
            continue;
        if (_stricmp(FlatName ? Reply->FlatDomainName : Reply->DomainName, Search->DomainName))
            continue;
        if (Search->SiteName[0] && _stricmp(Reply->DcSiteName, Search->SiteName))
            continue;
        if (!HasRequiredRoles(Reply->Flags, Search->Flags))
            continue;
        *Result = Entry->Result;
        Found = TRUE;
    }
    RtlReleaseSRWLockShared(&CacheLock);
    return Found;
}

static
VOID
AddToCache(
    _In_ ULONG Kind,
    _In_ const DC_RESULT *Result)
{
    PDC_CACHE_ENTRY NewEntry, Entry;
    PLIST_ENTRY ListEntry, Next;

    NewEntry = HeapAlloc(GetProcessHeap(), 0, sizeof(*NewEntry));
    if (!NewEntry)
        return;
    NewEntry->Kind = Kind;
    NewEntry->Time = GetTickCount64();
    NewEntry->Result = *Result;

    RtlAcquireSRWLockExclusive(&CacheLock);
    for (ListEntry = CacheListHead.Flink; ListEntry != &CacheListHead; ListEntry = Next)
    {
        Next = ListEntry->Flink;
        Entry = CONTAINING_RECORD(ListEntry, DC_CACHE_ENTRY, ListEntry);
        if (NewEntry->Time - Entry->Time >= DC_CACHE_LIFETIME ||
            (Entry->Kind == Kind && !_stricmp(Entry->Result.Reply.DomainName, Result->Reply.DomainName)))
        {
            RemoveEntryList(ListEntry);
            HeapFree(GetProcessHeap(), 0, Entry);
        }
    }
    InsertHeadList(&CacheListHead, &NewEntry->ListEntry);
    RtlReleaseSRWLockExclusive(&CacheLock);
}

static
PWSTR
AppendName(
    _Inout_ PWSTR *Next,
    _In_ PWSTR End,
    _In_ PCWSTR Prefix,
    _In_ PCSTR Name)
{
    PWSTR Start = *Next;
    SIZE_T PrefixLength = wcslen(Prefix);

    if (!Name[0])
        return NULL;
    CopyMemory(Start, Prefix, PrefixLength * sizeof(WCHAR));
    *Next += PrefixLength;
    *Next += MultiByteToWideChar(CP_UTF8, 0, Name, -1, *Next, (INT)(End - *Next));
    return Start;
}

static
DWORD
BuildInfo(
    _In_ const DC_RESULT *Result,
    _In_ BOOL FlatNames,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo)
{
    const DC_PING_REPLY *Reply = &Result->Reply;
    PDOMAIN_CONTROLLER_INFOW Info;
    PCSTR HostName = FlatNames ? Reply->FlatHostName : Reply->HostName;
    PCSTR DomainName = FlatNames ? Reply->FlatDomainName : Reply->DomainName;
    NET_API_STATUS Status;
    PWSTR Next, End;
    SIZE_T Length;

    Length = strlen(HostName) + strlen(DomainName) + strlen(Reply->ForestName) + strlen(Reply->DcSiteName) +
             strlen(Reply->ClientSiteName) + wcslen(Result->Address) + 6 + 4;
    Status = NetApiBufferAllocate((DWORD)(sizeof(*Info) + Length * sizeof(WCHAR)), (PVOID *)&Info);
    if (Status != NERR_Success)
        return Status;

    ZeroMemory(Info, sizeof(*Info));
    Next = (PWSTR)(Info + 1);
    End = Next + Length;
    Info->DomainControllerName = AppendName(&Next, End, L"\\\\", HostName);
    Info->DomainName = AppendName(&Next, End, L"", DomainName);
    Info->DnsForestName = AppendName(&Next, End, L"", Reply->ForestName);
    Info->DcSiteName = AppendName(&Next, End, L"", Reply->DcSiteName);
    Info->ClientSiteName = AppendName(&Next, End, L"", Reply->ClientSiteName);
    Info->DomainControllerAddress = Next;
    swprintf(Next, End - Next, L"\\\\%s", Result->Address);

    Info->DomainControllerAddressType = DS_INET_ADDRESS;
    Info->DomainGuid = Reply->DomainGuid;
    Info->Flags = Reply->Flags & DS_PING_FLAGS;
    if (Reply->ForestName[0])
        Info->Flags |= DS_DNS_FOREST_FLAG;
    if (!FlatNames)
        Info->Flags |= DS_DNS_CONTROLLER_FLAG | DS_DNS_DOMAIN_FLAG;

    *DomainControllerInfo = Info;
    return ERROR_SUCCESS;
}

static
DWORD
FindThroughDns(
    _In_ const DC_SEARCH *Search,
    _In_ ULONG Kind,
    _Out_ PDC_RESULT Result)
{
    PDC_RESULT Closer;
    WSADATA WsaData;
    DWORD Error;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
        return ERROR_NO_SUCH_DOMAIN;

    Error = FindInSite(Search, Search->SiteName, Result);

    /* TODO: DS_TRY_NEXTCLOSEST_SITE and DS_GOOD_TIMESERV_PREFERRED do not change which controller is chosen */
    if (Error == ERROR_SUCCESS && !Search->SiteName[0] && !(Search->Flags & DS_PDC_REQUIRED) &&
        !(Result->Reply.Flags & DS_CLOSEST_FLAG) && Result->Reply.ClientSiteName[0])
    {
        Closer = HeapAlloc(GetProcessHeap(), 0, sizeof(*Closer));
        if (Closer)
        {
            if (FindInSite(Search, Result->Reply.ClientSiteName, Closer) == ERROR_SUCCESS)
                *Result = *Closer;
            HeapFree(GetProcessHeap(), 0, Closer);
        }
    }
    WSACleanup();

    if (Error == ERROR_SUCCESS)
        AddToCache(Kind, Result);
    return Error;
}

DWORD
QueryOwnDomain(
    _Outptr_ PPOLICY_DNS_DOMAIN_INFO *Domain)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    LSA_HANDLE Policy;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION, &Policy);
    if (!NT_SUCCESS(Status))
        return LsaNtStatusToWinError(Status);
    Status = LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID *)Domain);
    LsaClose(Policy);
    if (!NT_SUCCESS(Status))
        return LsaNtStatusToWinError(Status);
    if (!(*Domain)->Sid || !(*Domain)->DnsDomainName.Length)
    {
        LsaFreeMemory(*Domain);
        return ERROR_NO_SUCH_DOMAIN;
    }
    return ERROR_SUCCESS;
}

BOOL
IsDomainName(
    _In_ const LSA_UNICODE_STRING *DomainName,
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return RtlEqualUnicodeString(DomainName, &String, TRUE);
}

static
DWORD
LocateInOwnDomain(
    _In_opt_ PCWSTR FlatName,
    _In_opt_ const GUID *DomainGuid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo)
{
    WCHAR DomainName[DNS_MAX_NAME_BUFFER_LENGTH];
    PPOLICY_DNS_DOMAIN_INFO Domain;
    DWORD Error;

    Error = QueryOwnDomain(&Domain);
    if (Error != ERROR_SUCCESS)
        return Error;
    if ((FlatName && !IsDomainName(&Domain->Name, FlatName)) || Domain->DnsDomainName.Length >= sizeof(DomainName))
        Error = ERROR_NO_SUCH_DOMAIN;
    else
        CopyMemory(DomainName, Domain->DnsDomainName.Buffer, Domain->DnsDomainName.Length);
    if (Error == ERROR_SUCCESS)
        DomainName[Domain->DnsDomainName.Length / sizeof(WCHAR)] = UNICODE_NULL;
    LsaFreeMemory(Domain);
    if (Error != ERROR_SUCCESS)
        return Error;

    /* TODO: a DNS domain name without a dot is not searched through DNS */
    if (!wcschr(DomainName, L'.'))
        return ERROR_NO_SUCH_DOMAIN;
    if (FlatName && !(Flags & DS_RETURN_DNS_NAME))
        Flags |= DS_RETURN_FLAT_NAME;
    return LocateDomainController(DomainName, DomainGuid, SiteName, Flags & ~(DS_IS_FLAT_NAME | DS_IS_DNS_NAME),
                                  DomainControllerInfo);
}

DWORD
LocateDomainController(
    _In_opt_ PCWSTR DomainName,
    _In_opt_ const GUID *DomainGuid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo)
{
    static const GUID NullGuid;
    BOOL IsFlat, IsDns, FoundByFlatName = FALSE;
    PDC_RESULT Result;
    DC_SEARCH Search;
    SIZE_T Length;
    ULONG Kind;
    DWORD Error;

    if (!DomainName || !DomainName[0])
        return LocateInOwnDomain(NULL, DomainGuid, SiteName, Flags, DomainControllerInfo);

    IsFlat = IsFlatName(DomainName);
    IsDns = CheckDnsName(DomainName) == ERROR_SUCCESS && CopyToUtf8(DomainName, Search.DomainName);
    if (!IsFlat && !IsDns)
        return ERROR_INVALID_DOMAINNAME;

    Error = CheckFlags(Flags);
    if (Error != ERROR_SUCCESS)
        return Error;

    if ((Flags & DS_IS_FLAT_NAME) || !wcschr(DomainName, L'.'))
        IsDns = FALSE;
    if (Flags & DS_IS_DNS_NAME)
        IsFlat = FALSE;
    if (!CopyToUtf8(DomainName, Search.DomainName))
        return ERROR_NO_SUCH_DOMAIN;
    if (IsDns)
    {
        Length = strlen(Search.DomainName);
        if (Length > 1 && Search.DomainName[Length - 1] == '.')
            Search.DomainName[Length - 1] = ANSI_NULL;
    }

    Search.SiteName[0] = ANSI_NULL;
    Search.DomainGuid = DomainGuid && !IsEqualGUID(DomainGuid, &NullGuid) ? DomainGuid : NULL;
    Search.Flags = Flags;
    Kind = Flags & (DS_GC_SERVER_REQUIRED | DS_ONLY_LDAP_NEEDED);

    if (IsDns && SiteName && SiteName[0])
    {
        Error = CheckDnsName(SiteName);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!CopyToUtf8(SiteName, Search.SiteName))
            return ERROR_INVALID_NAME;
    }

    Result = HeapAlloc(GetProcessHeap(), 0, sizeof(*Result));
    if (!Result)
        return ERROR_NOT_ENOUGH_MEMORY;

    Error = ERROR_NO_SUCH_DOMAIN;
    if (IsDns && FindInCache(&Search, FALSE, Kind, Result))
    {
        Error = ERROR_SUCCESS;
    }
    else if (IsFlat && FindInCache(&Search, TRUE, Kind, Result))
    {
        FoundByFlatName = TRUE;
        Error = ERROR_SUCCESS;
    }
    else if (IsDns)
    {
        Error = FindThroughDns(&Search, Kind, Result);
    }

    if (Error == ERROR_SUCCESS)
    {
        BOOL FlatNames = (Flags & DS_RETURN_FLAT_NAME) || (FoundByFlatName && !(Flags & DS_RETURN_DNS_NAME));

        Error = BuildInfo(Result, FlatNames, DomainControllerInfo);
    }
    HeapFree(GetProcessHeap(), 0, Result);
    if (Error == ERROR_NO_SUCH_DOMAIN && IsFlat && !IsDns)
        Error = LocateInOwnDomain(DomainName, DomainGuid, SiteName, Flags, DomainControllerInfo);
    return Error;
}
