/*
 * PROJECT:     LiberNT IP Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network connectivity level and cost hints
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "iphlpapi_private.h"
#include <netioapi.h>
#include <netiodef.h>
#include <strsafe.h>
#include <wine/nsi.h>
#include <libernt/nlaprobe.h>

#define NETWORK_LIST_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NetworkList"
#define MEDIA_COST_KEY NETWORK_LIST_KEY L"\\DefaultMediaCost"
#define MEDIA_COST_FIXED 2
#define HINT_RETRY_MS 1000

static const struct
{
    const NPI_MODULEID *Module;
    DWORD Table;
} HintTables[] =
{
    { &NPI_MS_IPV4_MODULEID, NSI_IP_INTERFACE_TABLE },
    { &NPI_MS_IPV6_MODULEID, NSI_IP_INTERFACE_TABLE },
    { &NPI_MS_IPV4_MODULEID, NSI_IP_UNICAST_TABLE },
    { &NPI_MS_IPV6_MODULEID, NSI_IP_UNICAST_TABLE },
    { &NPI_MS_IPV4_MODULEID, NSI_IP_FORWARD_TABLE },
    { &NPI_MS_IPV6_MODULEID, NSI_IP_FORWARD_TABLE },
};

static const PCWSTR HintKeys[] = { NLA_SERVICE_KEY, NETWORK_LIST_KEY };

#define HINT_SOURCE_COUNT (ARRAYSIZE(HintTables) + ARRAYSIZE(HintKeys))

typedef struct _HINT_REGISTRATION
{
    struct _HINT_REGISTRATION *Next;
    PNETWORK_CONNECTIVITY_HINT_CHANGE_CALLBACK Callback;
    PVOID Context;
    BOOLEAN Initial;
    BOOLEAN FreeOnExit;
    NL_NETWORK_CONNECTIVITY_HINT Hint;
    HANDLE Thread;
    DWORD ThreadId;
    HANDLE Events[1 + HINT_SOURCE_COUNT];
    OVERLAPPED Overlapped[ARRAYSIZE(HintTables)];
    HKEY Keys[ARRAYSIZE(HintKeys)];
} HINT_REGISTRATION;

static SRWLOCK HintLock = SRWLOCK_INIT;
static HINT_REGISTRATION *HintRegistrations;

static DWORD
GetAdapters(IP_ADAPTER_ADDRESSES **Adapters)
{
    const ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
    IP_ADAPTER_ADDRESSES *Buffer = NULL;
    ULONG Size = 0;
    DWORD Error;

    *Adapters = NULL;
    while ((Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Buffer, &Size)) == ERROR_BUFFER_OVERFLOW)
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Error == NO_ERROR)
        *Adapters = Buffer;
    else
        HeapFree(GetProcessHeap(), 0, Buffer);
    return (Error == ERROR_NO_DATA) ? NO_ERROR : Error;
}

static BOOL
IsConnected(const IP_ADAPTER_ADDRESSES *Adapter)
{
    return Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK && Adapter->OperStatus == IfOperStatusUp;
}

static BOOL
HasUsableAddress(const IP_ADAPTER_ADDRESSES *Adapter, ADDRESS_FAMILY Family)
{
    const IP_ADAPTER_UNICAST_ADDRESS *Unicast;

    for (Unicast = Adapter->FirstUnicastAddress; Unicast; Unicast = Unicast->Next)
    {
        const SOCKADDR *Address = Unicast->Address.lpSockaddr;

        if (Address->sa_family != Family ||
            (Unicast->DadState != IpDadStatePreferred && Unicast->DadState != IpDadStateDeprecated))
        {
            continue;
        }
        if (Family == AF_INET || !IN6_IS_ADDR_LINKLOCAL(&((const SOCKADDR_IN6 *)Address)->sin6_addr))
            return TRUE;
    }
    return FALSE;
}

static DWORD
GetProbeResult(const IP_ADAPTER_ADDRESSES *Adapter, PCWSTR Family)
{
    WCHAR Path[MAX_PATH];
    DWORD Result, Size = sizeof(Result);

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), NLA_CONNECTIVITY_KEY L"\\%S", Adapter->AdapterName)) ||
        RegGetValueW(HKEY_LOCAL_MACHINE, Path, Family, RRF_RT_REG_DWORD, NULL, &Result, &Size) != ERROR_SUCCESS)
    {
        return NlaProbeNotRun;
    }
    return Result;
}

static NL_NETWORK_CONNECTIVITY_LEVEL_HINT
GetLevel(const IP_ADAPTER_ADDRESSES *Adapter)
{
    BOOL Ipv4 = HasUsableAddress(Adapter, AF_INET), Ipv6 = HasUsableAddress(Adapter, AF_INET6);
    DWORD Ipv4Result = Ipv4 ? GetProbeResult(Adapter, NLA_CONNECTIVITY_IPV4) : NlaProbeNotRun;
    DWORD Ipv6Result = Ipv6 ? GetProbeResult(Adapter, NLA_CONNECTIVITY_IPV6) : NlaProbeNotRun;

    if (Ipv4Result == NlaProbeInternet || Ipv6Result == NlaProbeInternet)
        return NetworkConnectivityLevelHintInternetAccess;
    if (Ipv4Result == NlaProbeCaptivePortal || Ipv6Result == NlaProbeCaptivePortal)
        return NetworkConnectivityLevelHintConstrainedInternetAccess;
    return (Ipv4 || Ipv6) ? NetworkConnectivityLevelHintLocalAccess : NetworkConnectivityLevelHintNone;
}

/* TODO: variable cost, data limits and roaming are not reported */
static NL_NETWORK_CONNECTIVITY_COST_HINT
GetCost(const IP_ADAPTER_ADDRESSES *Adapter)
{
    DWORD Value, Size = sizeof(Value);
    PCWSTR Name = L"Default";

    if (Adapter->IfType == IF_TYPE_ETHERNET_CSMACD)
        Name = L"Ethernet";
    else if (Adapter->IfType == IF_TYPE_IEEE80211)
        Name = L"WiFi";

    if (RegGetValueW(HKEY_LOCAL_MACHINE, MEDIA_COST_KEY, Name, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL,
                     &Value, &Size) == ERROR_SUCCESS &&
        Value == MEDIA_COST_FIXED)
    {
        return NetworkConnectivityCostHintFixed;
    }
    return NetworkConnectivityCostHintUnrestricted;
}

NETIOAPI_API
GetNetworkConnectivityHint(
    _Out_ NL_NETWORK_CONNECTIVITY_HINT *ConnectivityHint)
{
    const IP_ADAPTER_ADDRESSES *Adapter, *Best = NULL;
    NL_NETWORK_CONNECTIVITY_LEVEL_HINT Level, BestLevel = NetworkConnectivityLevelHintNone;
    IP_ADAPTER_ADDRESSES *Adapters;
    DWORD Error;

    ZeroMemory(ConnectivityHint, sizeof(*ConnectivityHint));
    Error = GetAdapters(&Adapters);
    if (Error != NO_ERROR)
        return Error;

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (!IsConnected(Adapter))
            continue;
        Level = GetLevel(Adapter);
        /* Windows 11 reports a captive portal only for the interface itself */
        if (Level == NetworkConnectivityLevelHintConstrainedInternetAccess)
            Level = NetworkConnectivityLevelHintLocalAccess;
        if (!Best || Level > BestLevel)
        {
            Best = Adapter;
            BestLevel = Level;
        }
    }

    ConnectivityHint->ConnectivityLevel = BestLevel;
    if (Best)
        ConnectivityHint->ConnectivityCost = GetCost(Best);
    HeapFree(GetProcessHeap(), 0, Adapters);
    return NO_ERROR;
}

NETIOAPI_API
GetNetworkConnectivityHintForInterface(
    _In_ NET_IFINDEX InterfaceIndex,
    _Out_ NL_NETWORK_CONNECTIVITY_HINT *ConnectivityHint)
{
    const IP_ADAPTER_ADDRESSES *Adapter;
    IP_ADAPTER_ADDRESSES *Adapters;
    DWORD Error;

    ZeroMemory(ConnectivityHint, sizeof(*ConnectivityHint));
    Error = GetAdapters(&Adapters);
    if (Error != NO_ERROR)
        return Error;

    Error = ERROR_FILE_NOT_FOUND;
    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (!InterfaceIndex || (Adapter->IfIndex != InterfaceIndex && Adapter->Ipv6IfIndex != InterfaceIndex))
            continue;
        if (IsConnected(Adapter))
        {
            ConnectivityHint->ConnectivityLevel = GetLevel(Adapter);
            ConnectivityHint->ConnectivityCost = GetCost(Adapter);
            Error = NO_ERROR;
        }
        break;
    }
    HeapFree(GetProcessHeap(), 0, Adapters);
    return Error;
}

static VOID
FreeRegistration(HINT_REGISTRATION *Registration)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Registration->Keys); i++)
    {
        if (Registration->Keys[i])
            RegCloseKey(Registration->Keys[i]);
    }
    for (i = 0; i < ARRAYSIZE(Registration->Events); i++)
    {
        if (Registration->Events[i])
            CloseHandle(Registration->Events[i]);
    }
    if (Registration->Thread)
        CloseHandle(Registration->Thread);
    HeapFree(GetProcessHeap(), 0, Registration);
}

static BOOL
WatchSource(HINT_REGISTRATION *Registration, ULONG Source)
{
    HANDLE Event = Registration->Events[1 + Source], Handle;

    if (Source < ARRAYSIZE(HintTables))
    {
        OVERLAPPED *Overlapped = &Registration->Overlapped[Source];

        ZeroMemory(Overlapped, sizeof(*Overlapped));
        Overlapped->hEvent = Event;
        return NsiRequestChangeNotification(0, HintTables[Source].Module, HintTables[Source].Table, Overlapped,
                                            &Handle) == ERROR_IO_PENDING;
    }
    if (!Registration->Keys[Source - ARRAYSIZE(HintTables)])
        return TRUE;
    return RegNotifyChangeKeyValue(Registration->Keys[Source - ARRAYSIZE(HintTables)], TRUE,
                                   REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, Event, TRUE) == ERROR_SUCCESS;
}

static DWORD WINAPI
HintThread(PVOID Parameter)
{
    HINT_REGISTRATION *Registration = Parameter;
    BOOL Notify = Registration->Initial;
    NL_NETWORK_CONNECTIVITY_HINT Hint;
    ULONG Unwatched = (1 << HINT_SOURCE_COUNT) - 1, i;
    DWORD Wait;

    for (;;)
    {
        for (i = 0; i < HINT_SOURCE_COUNT; i++)
        {
            if ((Unwatched & (1 << i)) && WatchSource(Registration, i))
                Unwatched &= ~(1 << i);
        }
        if (GetNetworkConnectivityHint(&Hint) == NO_ERROR &&
            (Notify || memcmp(&Hint, &Registration->Hint, sizeof(Hint)) != 0))
        {
            if (WaitForSingleObject(Registration->Events[0], 0) == WAIT_OBJECT_0)
                break;
            Notify = FALSE;
            Registration->Hint = Hint;
            if (Registration->Callback)
                Registration->Callback(Registration->Context, Hint);
        }
        Wait = WaitForMultipleObjects(ARRAYSIZE(Registration->Events), Registration->Events, FALSE,
                                      Unwatched ? HINT_RETRY_MS : INFINITE);
        if (Wait == WAIT_OBJECT_0 || Wait == WAIT_FAILED)
            break;
        if (Wait != WAIT_TIMEOUT)
            Unwatched |= 1 << (Wait - WAIT_OBJECT_0 - 1);
    }

    for (i = 0; i < ARRAYSIZE(HintTables); i++)
        NsiCancelChangeNotification(&Registration->Overlapped[i]);
    if (Registration->FreeOnExit)
        FreeRegistration(Registration);
    return 0;
}

NETIOAPI_API
NotifyNetworkConnectivityHintChange(
    _In_ PNETWORK_CONNECTIVITY_HINT_CHANGE_CALLBACK Callback,
    _In_opt_ PVOID CallerContext,
    _In_ BOOLEAN InitialNotification,
    _Out_ PHANDLE NotificationHandle)
{
    HINT_REGISTRATION *Registration;
    DWORD Error;
    ULONG i;

    *NotificationHandle = NULL;
    Registration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Registration));
    if (!Registration)
        return ERROR_NOT_ENOUGH_MEMORY;
    Registration->Callback = Callback;
    Registration->Context = CallerContext;
    Registration->Initial = InitialNotification;

    Error = GetNetworkConnectivityHint(&Registration->Hint);
    for (i = 0; Error == NO_ERROR && i < ARRAYSIZE(Registration->Events); i++)
    {
        /* The stop event is the only one that stays signaled */
        Registration->Events[i] = CreateEventW(NULL, i == 0, FALSE, NULL);
        if (!Registration->Events[i])
            Error = GetLastError();
    }
    for (i = 0; Error == NO_ERROR && i < ARRAYSIZE(HintKeys); i++)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, HintKeys[i], 0, KEY_NOTIFY | KEY_WOW64_64KEY, &Registration->Keys[i]) != ERROR_SUCCESS)
            Registration->Keys[i] = NULL;
    }
    if (Error == NO_ERROR)
    {
        Registration->Thread = CreateThread(NULL, 0, HintThread, Registration, CREATE_SUSPENDED, &Registration->ThreadId);
        if (!Registration->Thread)
            Error = GetLastError();
    }
    if (Error != NO_ERROR)
    {
        FreeRegistration(Registration);
        return Error;
    }

    AcquireSRWLockExclusive(&HintLock);
    Registration->Next = HintRegistrations;
    HintRegistrations = Registration;
    ReleaseSRWLockExclusive(&HintLock);
    *NotificationHandle = Registration;
    ResumeThread(Registration->Thread);
    return NO_ERROR;
}

DWORD
IphlpapiCancelHintNotification(HANDLE Handle)
{
    HINT_REGISTRATION **Link, *Registration;

    AcquireSRWLockExclusive(&HintLock);
    for (Link = &HintRegistrations; *Link && *Link != Handle; Link = &(*Link)->Next);
    Registration = *Link;
    if (Registration)
        *Link = Registration->Next;
    ReleaseSRWLockExclusive(&HintLock);
    if (!Registration)
        return ERROR_INVALID_HANDLE;

    if (Registration->ThreadId == GetCurrentThreadId())
    {
        Registration->FreeOnExit = TRUE;
        SetEvent(Registration->Events[0]);
        return NO_ERROR;
    }
    SetEvent(Registration->Events[0]);
    WaitForSingleObject(Registration->Thread, INFINITE);
    FreeRegistration(Registration);
    return NO_ERROR;
}
