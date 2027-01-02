/*
 * PROJECT:     LiberNT DNS API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DNS-SD service registration over multicast DNS
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include "mdns.h"

#define NDEBUG
#include <debug.h>

#define MDNS_PORT       5353
#define MDNS_GROUP      0xe00000fb
#define MAX_INTERFACES  32
#define MAX_ADDRESSES   128
#define MAX_RENAMES     16
#define RENAME_ROOM     32

typedef struct _REGISTRATION
{
    LIST_ENTRY Entry;
    PVOID Id;
    PDNS_SERVICE_INSTANCE Instance;
    PDNS_SERVICE_REGISTER_COMPLETE Callback;
    PVOID Context;
    PDNS_SERVICE_REGISTER_COMPLETE StopCallback;
    PVOID StopContext;
    HANDLE StopEvent;
    HMODULE Module;
    ULONG InterfaceIndex;
    PWSTR Requested;
    ULONG Renames;
    BOOL Announced;
    BOOL Cancelled;

    MDNS_SERVICE Service;
    IP4_ADDRESS Ip4;
    IP6_ADDRESS Ip6;
    SOCKET Socket;
    ULONG Addresses[MAX_INTERFACES];
    ULONG AddressCount;
} REGISTRATION, *PREGISTRATION;

static SRWLOCK RegistrationLock = SRWLOCK_INIT;
static LIST_ENTRY Registrations = { &Registrations, &Registrations };
static ULONG_PTR NextId;

static PWSTR
CopyString(PCWSTR String)
{
    SIZE_T Size;
    PWSTR Copy;

    if (!String)
        return NULL;

    Size = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Copy)
        memcpy(Copy, String, Size);
    return Copy;
}

static PVOID
CopyData(const VOID *Data, SIZE_T Size)
{
    PVOID Copy;

    if (!Data)
        return NULL;

    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Copy)
        memcpy(Copy, Data, Size);
    return Copy;
}

static VOID
FreeStrings(PWSTR *Strings, DWORD Count)
{
    DWORD i;

    if (!Strings)
        return;

    for (i = 0; i < Count; i++)
        HeapFree(GetProcessHeap(), 0, Strings[i]);
    HeapFree(GetProcessHeap(), 0, Strings);
}

VOID WINAPI
DnsServiceFreeInstance(PDNS_SERVICE_INSTANCE Instance)
{
    if (!Instance)
        return;

    HeapFree(GetProcessHeap(), 0, Instance->pszInstanceName);
    HeapFree(GetProcessHeap(), 0, Instance->pszHostName);
    HeapFree(GetProcessHeap(), 0, Instance->ip4Address);
    HeapFree(GetProcessHeap(), 0, Instance->ip6Address);
    FreeStrings(Instance->keys, Instance->dwPropertyCount);
    FreeStrings(Instance->values, Instance->dwPropertyCount);
    HeapFree(GetProcessHeap(), 0, Instance);
}

static PWSTR *
CopyStrings(PCWSTR *Strings, DWORD Count)
{
    PWSTR *Copy;
    DWORD i;

    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(*Copy));
    if (!Copy)
        return NULL;

    for (i = 0; i < Count; i++)
    {
        Copy[i] = CopyString(Strings[i]);
        if (!Copy[i] && Strings[i])
        {
            FreeStrings(Copy, Count);
            return NULL;
        }
    }
    return Copy;
}

PDNS_SERVICE_INSTANCE WINAPI
DnsServiceConstructInstance(PCWSTR pServiceName,
                            PCWSTR pHostName,
                            PIP4_ADDRESS pIp4,
                            PIP6_ADDRESS pIp6,
                            WORD wPort,
                            WORD wPriority,
                            WORD wWeight,
                            DWORD dwPropertiesCount,
                            PCWSTR *keys,
                            PCWSTR *values)
{
    PDNS_SERVICE_INSTANCE Instance;

    if (!pServiceName || !pHostName || (dwPropertiesCount && (!keys || !values)) ||
        dwPropertiesCount > MAXUSHORT)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Instance = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Instance));
    if (!Instance)
        goto Failed;

    Instance->wPort = wPort;
    Instance->wPriority = wPriority;
    Instance->wWeight = wWeight;
    Instance->pszInstanceName = CopyString(pServiceName);
    Instance->pszHostName = CopyString(pHostName);
    Instance->ip4Address = CopyData(pIp4, sizeof(*pIp4));
    Instance->ip6Address = CopyData(pIp6, sizeof(*pIp6));
    if (!Instance->pszInstanceName || !Instance->pszHostName ||
        (pIp4 && !Instance->ip4Address) || (pIp6 && !Instance->ip6Address))
    {
        goto Failed;
    }

    if (dwPropertiesCount)
    {
        Instance->dwPropertyCount = dwPropertiesCount;
        Instance->keys = CopyStrings(keys, dwPropertiesCount);
        Instance->values = CopyStrings(values, dwPropertiesCount);
        if (!Instance->keys || !Instance->values)
            goto Failed;
    }
    return Instance;

Failed:
    DnsServiceFreeInstance(Instance);
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
}

static PDNS_SERVICE_INSTANCE
CopyInstance(PDNS_SERVICE_INSTANCE Instance)
{
    PDNS_SERVICE_INSTANCE Copy;

    Copy = DnsServiceConstructInstance(Instance->pszInstanceName,
                                       Instance->pszHostName,
                                       Instance->ip4Address,
                                       Instance->ip6Address,
                                       Instance->wPort,
                                       Instance->wPriority,
                                       Instance->wWeight,
                                       Instance->dwPropertyCount,
                                       (PCWSTR *)Instance->keys,
                                       (PCWSTR *)Instance->values);
    if (Copy)
        Copy->dwInterfaceIndex = Instance->dwInterfaceIndex;
    return Copy;
}

static char *
ToUtf8(PCWSTR String)
{
    char *Utf8;
    int Size;

    if (!String)
        return NULL;

    Size = WideCharToMultiByte(CP_UTF8, 0, String, -1, NULL, 0, NULL, NULL);
    if (!Size)
        return NULL;
    Utf8 = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Utf8)
        WideCharToMultiByte(CP_UTF8, 0, String, -1, Utf8, Size, NULL, NULL);
    return Utf8;
}

static VOID
FreeService(MDNS_SERVICE *Service)
{
    unsigned int i;

    HeapFree(GetProcessHeap(), 0, (PVOID)Service->InstanceName);
    HeapFree(GetProcessHeap(), 0, (PVOID)Service->HostName);
    for (i = 0; i < Service->PropertyCount; i++)
    {
        if (Service->Keys)
            HeapFree(GetProcessHeap(), 0, Service->Keys[i]);
        if (Service->Values)
            HeapFree(GetProcessHeap(), 0, Service->Values[i]);
    }
    HeapFree(GetProcessHeap(), 0, Service->Keys);
    HeapFree(GetProcessHeap(), 0, Service->Values);
}

static VOID
FreeRegistration(PREGISTRATION Registration)
{
    if (Registration->StopEvent)
        CloseHandle(Registration->StopEvent);
    FreeService(&Registration->Service);
    DnsServiceFreeInstance(Registration->Instance);
    HeapFree(GetProcessHeap(), 0, Registration->Requested);
    HeapFree(GetProcessHeap(), 0, Registration);
}

static BOOL
InitService(PREGISTRATION Registration)
{
    PDNS_SERVICE_INSTANCE Instance = Registration->Instance;
    MDNS_SERVICE *Service = &Registration->Service;
    DWORD i;

    Service->InstanceName = ToUtf8(Instance->pszInstanceName);
    Service->HostName = ToUtf8(Instance->pszHostName);
    if (!Service->InstanceName || !Service->HostName)
        return FALSE;

    if (Instance->ip4Address)
    {
        Registration->Ip4 = *Instance->ip4Address;
        Service->Ip4 = (const unsigned char *)&Registration->Ip4;
    }
    if (Instance->ip6Address)
    {
        Registration->Ip6 = *Instance->ip6Address;
        Service->Ip6 = (const unsigned char *)&Registration->Ip6;
    }
    Service->Port = Instance->wPort;
    Service->Priority = Instance->wPriority;
    Service->Weight = Instance->wWeight;
    Service->PropertyCount = Instance->dwPropertyCount;
    if (!Service->PropertyCount)
        return TRUE;

    Service->Keys = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                              Service->PropertyCount * sizeof(*Service->Keys));
    Service->Values = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                Service->PropertyCount * sizeof(*Service->Values));
    if (!Service->Keys || !Service->Values)
        return FALSE;

    for (i = 0; i < Service->PropertyCount; i++)
    {
        Service->Keys[i] = ToUtf8(Instance->keys[i]);
        Service->Values[i] = ToUtf8(Instance->values[i]);
        if (!Service->Keys[i] || (!Service->Values[i] && Instance->values[i]))
            return FALSE;
    }
    return TRUE;
}

/* Windows appends "(1)", "(2)" and so on to the instance label of a name that is in use */
static BOOL
Rename(PREGISTRATION Registration)
{
    PCWSTR Original = Registration->Requested, Suffix = NULL, Next;
    WCHAR Number[16];
    PWSTR Name;
    SIZE_T Length;
    int Label;
    char *Utf8;

    for (Next = Original; *Next; Next++)
    {
        if (!_wcsnicmp(Next, L"._tcp", 5) || !_wcsnicmp(Next, L"._udp", 5))
            Suffix = Next;
    }
    if (!Suffix)
        return FALSE;
    while (Suffix > Original && Suffix[-1] != L'.')
        Suffix--;
    if (Suffix == Original)
        return FALSE;
    Suffix--;

    _snwprintf(Number, ARRAYSIZE(Number), L"(%lu)", ++Registration->Renames);

    /* A DNS label holds 63 bytes, and the number has to fit in it */
    Label = (int)(Suffix - Original);
    while (Label > 0 &&
           WideCharToMultiByte(CP_UTF8, 0, Original, Label, NULL, 0, NULL, NULL) +
           (int)wcslen(Number) > 63)
    {
        Label--;
        if (Label > 0 && IS_HIGH_SURROGATE(Original[Label - 1]))
            Label--;
    }

    Length = Label + wcslen(Number) + wcslen(Suffix) + 1;
    Name = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Name)
        return FALSE;
    memcpy(Name, Original, Label * sizeof(WCHAR));
    wcscpy(Name + Label, Number);
    wcscat(Name, Suffix);
    Utf8 = ToUtf8(Name);
    if (!Utf8)
    {
        HeapFree(GetProcessHeap(), 0, Name);
        return FALSE;
    }

    HeapFree(GetProcessHeap(), 0, Registration->Instance->pszInstanceName);
    Registration->Instance->pszInstanceName = Name;
    HeapFree(GetProcessHeap(), 0, (PVOID)Registration->Service.InstanceName);
    Registration->Service.InstanceName = Utf8;
    return TRUE;
}

static BOOL
NameInUse(PREGISTRATION Self)
{
    PREGISTRATION Registration;
    PLIST_ENTRY Entry;

    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        if (Registration != Self &&
            !_wcsicmp(Registration->Instance->pszInstanceName, Self->Instance->pszInstanceName))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Takes the next name that no registration of this process uses, with RegistrationLock held */
static BOOL
RenameToUnused(PREGISTRATION Registration)
{
    do
    {
        if (Registration->Renames >= MAX_RENAMES || !Rename(Registration))
            return FALSE;
    } while (NameInUse(Registration));
    return TRUE;
}

static VOID
FindInterfaces(PREGISTRATION Registration)
{
    PIP_ADAPTER_ADDRESSES Adapters = NULL, Adapter;
    PIP_ADAPTER_UNICAST_ADDRESS Unicast;
    ULONG Size = 16 * 1024, Error, Flags;
    ULONG Loopback = 0, i;

    Registration->AddressCount = 0;
    Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    for (i = 0; i < 3; i++)
    {
        Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Adapters)
            return;
        Error = GetAdaptersAddresses(AF_INET, Flags, NULL, Adapters, &Size);
        if (Error == NO_ERROR)
            break;
        HeapFree(GetProcessHeap(), 0, Adapters);
        Adapters = NULL;
        if (Error != ERROR_BUFFER_OVERFLOW)
            return;
    }

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->OperStatus != IfOperStatusUp || !Adapter->FirstUnicastAddress ||
            (Registration->InterfaceIndex && Adapter->IfIndex != Registration->InterfaceIndex))
        {
            continue;
        }

        Unicast = Adapter->FirstUnicastAddress;
        i = ((struct sockaddr_in *)Unicast->Address.lpSockaddr)->sin_addr.s_addr;
        if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            Loopback = i;
        else if (Registration->AddressCount < MAX_INTERFACES)
            Registration->Addresses[Registration->AddressCount++] = i;
    }
    HeapFree(GetProcessHeap(), 0, Adapters);

    if (!Registration->AddressCount && Loopback)
        Registration->Addresses[Registration->AddressCount++] = Loopback;
}

static BOOL
OpenSocket(PREGISTRATION Registration)
{
    struct sockaddr_in Local = { 0 };
    struct ip_mreq Group;
    BOOL Enable = TRUE;
    DWORD Ttl = 255, Joined = 0, i;
    SOCKET Socket;

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Socket == INVALID_SOCKET)
        return FALSE;
    Registration->Socket = Socket;

    Local.sin_family = AF_INET;
    Local.sin_port = htons(MDNS_PORT);
    if (setsockopt(Socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&Enable, sizeof(Enable)) ||
        bind(Socket, (struct sockaddr *)&Local, sizeof(Local)))
    {
        return FALSE;
    }

    /* TODO: multicast DNS over IPv6 */
    FindInterfaces(Registration);
    for (i = 0; i < Registration->AddressCount; i++)
    {
        Group.imr_multiaddr.s_addr = htonl(MDNS_GROUP);
        Group.imr_interface.s_addr = Registration->Addresses[i];
        if (!setsockopt(Socket, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&Group, sizeof(Group)))
            Joined++;
    }
    setsockopt(Socket, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&Ttl, sizeof(Ttl));
    return Joined != 0;
}

typedef enum _MDNS_MESSAGE
{
    MdnsProbe,
    MdnsAnnouncement,
    MdnsGoodbye
} MDNS_MESSAGE;

static VOID
Multicast(PREGISTRATION Registration, MDNS_MESSAGE Kind)
{
    unsigned char Message[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Service = Registration->Service;
    struct sockaddr_in Group = { 0 };
    struct in_addr Interface;
    int Length;
    ULONG i;

    Group.sin_family = AF_INET;
    Group.sin_port = htons(MDNS_PORT);
    Group.sin_addr.s_addr = htonl(MDNS_GROUP);
    for (i = 0; i < Registration->AddressCount; i++)
    {
        Interface.s_addr = Registration->Addresses[i];
        if (!Registration->Instance->ip4Address)
            Service.Ip4 = (const unsigned char *)&Registration->Addresses[i];

        if (Kind == MdnsProbe)
            Length = MdnsBuildProbe(&Service, Message, sizeof(Message));
        else
            Length = MdnsBuildAnnouncement(&Service, Kind == MdnsGoodbye, Message, sizeof(Message));

        setsockopt(Registration->Socket, IPPROTO_IP, IP_MULTICAST_IF,
                   (const char *)&Interface, sizeof(Interface));
        if (Length)
        {
            sendto(Registration->Socket, (const char *)Message, Length, 0,
                   (struct sockaddr *)&Group, sizeof(Group));
        }
    }
}

/* Gives the address of the interface whose subnet holds the sender */
static BOOL
FindLink(PREGISTRATION Registration, ULONG Source, struct in_addr *Interface)
{
    struct { DWORD Count; MIB_IPADDRROW Rows[MAX_ADDRESSES]; } Table;
    ULONG Size = sizeof(Table), i, j;

    if (GetIpAddrTable((PMIB_IPADDRTABLE)&Table, &Size, FALSE) != NO_ERROR)
        return FALSE;

    for (i = 0; i < Table.Count; i++)
    {
        if (!Table.Rows[i].dwAddr || (Source ^ Table.Rows[i].dwAddr) & Table.Rows[i].dwMask)
            continue;

        for (j = 0; j < Registration->AddressCount; j++)
        {
            if (Registration->Addresses[j] == Table.Rows[i].dwAddr)
                Interface->s_addr = Table.Rows[i].dwAddr;
        }
        return TRUE;
    }
    return FALSE;
}

static BOOL
Listen(PREGISTRATION Registration, HANDLE Event)
{
    if (Registration->Socket != INVALID_SOCKET)
        closesocket(Registration->Socket);
    Registration->Socket = INVALID_SOCKET;
    return OpenSocket(Registration) && !WSAEventSelect(Registration->Socket, Event, FD_READ);
}

/* The address of the interface that reaches a sender outside every subnet */
static VOID
FindRoute(PREGISTRATION Registration, ULONG Source, struct in_addr *Interface)
{
    struct { DWORD Count; MIB_IPADDRROW Rows[MAX_ADDRESSES]; } Table;
    ULONG Size = sizeof(Table), i, j;
    DWORD Index;

    if (GetBestInterface(Source, &Index) != NO_ERROR ||
        GetIpAddrTable((PMIB_IPADDRTABLE)&Table, &Size, FALSE) != NO_ERROR)
    {
        return;
    }

    for (i = 0; i < Table.Count; i++)
    {
        for (j = 0; Table.Rows[i].dwIndex == Index && j < Registration->AddressCount; j++)
        {
            if (Registration->Addresses[j] == Table.Rows[i].dwAddr)
                Interface->s_addr = Table.Rows[i].dwAddr;
        }
    }
}

/* Returns TRUE when another host owns the instance name */
static BOOL
Receive(PREGISTRATION Registration)
{
    unsigned char Query[MDNS_MAX_MESSAGE], Response[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Service = Registration->Service;
    struct sockaddr_in From, To = { 0 };
    int FromLength = sizeof(From), Length;
    struct in_addr Interface;
    BOOL Legacy;

    Length = recvfrom(Registration->Socket, (char *)Query, sizeof(Query), 0,
                      (struct sockaddr *)&From, &FromLength);
    if (Length <= 0)
        return FALSE;

    Legacy = From.sin_port != htons(MDNS_PORT);
    Interface.s_addr = Registration->AddressCount ? Registration->Addresses[0] : 0;

    /* A unicast answer goes to local subnets only, multicast traffic counts from any, RFC 6762 section 11 */
    if (!FindLink(Registration, From.sin_addr.s_addr, &Interface))
    {
        if (Legacy)
            return FALSE;
        FindRoute(Registration, From.sin_addr.s_addr, &Interface);
    }
    if (!Legacy && MdnsIsConflict(&Service, Query, Length))
        return TRUE;

    /* TODO: known-answer suppression and the multicast rate limit, RFC 6762 sections 6 and 7.1 */
    if (!Registration->Announced || !Registration->AddressCount)
        return FALSE;

    To.sin_family = AF_INET;
    To.sin_port = htons(MDNS_PORT);
    To.sin_addr.s_addr = htonl(MDNS_GROUP);
    if (Legacy)
        To = From;
    if (!Registration->Instance->ip4Address)
        Service.Ip4 = (const unsigned char *)&Interface;

    Length = MdnsBuildResponse(&Service, Query, Length, Legacy, Response, sizeof(Response));
    if (Length)
    {
        if (!Legacy)
        {
            setsockopt(Registration->Socket, IPPROTO_IP, IP_MULTICAST_IF,
                       (const char *)&Interface, sizeof(Interface));
        }
        sendto(Registration->Socket, (const char *)Response, Length, 0,
               (struct sockaddr *)&To, sizeof(To));
    }
    return FALSE;
}

static VOID
Complete(PDNS_SERVICE_REGISTER_COMPLETE Callback, PVOID Context, DWORD Status,
         PDNS_SERVICE_INSTANCE Instance)
{
    if (Callback)
        Callback(Status, Context, Instance ? CopyInstance(Instance) : NULL);
}

static DWORD WINAPI
RegistrationThread(PVOID Parameter)
{
    PREGISTRATION Registration = Parameter;
    HMODULE Module = Registration->Module;
    HANDLE Handles[3] = { Registration->StopEvent, NULL, NULL };
    OVERLAPPED Change = { 0 };
    HANDLE ChangeHandle;
    DWORD Status = ERROR_SUCCESS, Wait, Timeout, Sent = 0;
    ULONGLONG Due, Now;
    BOOL WsaStarted, Cancelled;
    WSADATA WsaData;

    WsaStarted = !WSAStartup(MAKEWORD(2, 2), &WsaData);
    Registration->Socket = INVALID_SOCKET;
    if (!WsaStarted || !(Handles[1] = CreateEventW(NULL, FALSE, FALSE, NULL)) ||
        !(Handles[2] = CreateEventW(NULL, FALSE, FALSE, NULL)))
    {
        Status = ERROR_NETWORK_UNREACHABLE;
    }
    else
    {
        /* Armed before the interfaces are read, so that no change is lost */
        Change.hEvent = Handles[1];
        NotifyAddrChange(&ChangeHandle, &Change);
        if (!Listen(Registration, Handles[2]))
            Status = ERROR_NETWORK_UNREACHABLE;
    }

    /* Three probes 250 ms apart, then two announcements 1 s apart, RFC 6762 section 8 */
    Due = GetTickCount64();
    while (Status == ERROR_SUCCESS)
    {
        /* The timer is checked first, so that steady traffic cannot hold it back */
        Now = GetTickCount64();
        if (Due != MAXULONGLONG && Now >= Due)
        {
            if (Sent < 3)
            {
                Multicast(Registration, MdnsProbe);
                Due = Now + 250;
            }
            else if (Sent == 3)
            {
                Multicast(Registration, MdnsAnnouncement);
                Due = Now + 1000;

                if (!Registration->Announced)
                {
                    AcquireSRWLockExclusive(&RegistrationLock);
                    Cancelled = Registration->Cancelled;
                    if (!Cancelled)
                        Registration->Announced = TRUE;
                    ReleaseSRWLockExclusive(&RegistrationLock);
                    if (Cancelled)
                    {
                        Multicast(Registration, MdnsGoodbye);
                        break;
                    }

                    Complete(Registration->Callback, Registration->Context, ERROR_SUCCESS,
                             Registration->Instance);
                }
            }
            else
            {
                Multicast(Registration, MdnsAnnouncement);
                Due = MAXULONGLONG;
            }
            Sent++;
        }

        Timeout = Due == MAXULONGLONG ? INFINITE : Due > Now ? (DWORD)(Due - Now) : 0;
        Wait = WaitForMultipleObjects(3, Handles, FALSE, Timeout);
        if (Wait == WAIT_OBJECT_0)
            break;

        if (Wait == WAIT_OBJECT_0 + 2)
        {
            /* TODO: simultaneous probe tiebreaking and conflicts after the announcement, RFC 6762 sections 8.2 and 9 */
            if (Receive(Registration) && !Registration->Announced)
            {
                BOOL Renamed;

                AcquireSRWLockExclusive(&RegistrationLock);
                Renamed = RenameToUnused(Registration);
                ReleaseSRWLockExclusive(&RegistrationLock);
                if (Renamed)
                {
                    Sent = 0;
                    Due = GetTickCount64();
                }
                else
                {
                    Status = DNS_ERROR_RECORD_ALREADY_EXISTS;
                }
            }
        }
        else if (Wait == WAIT_OBJECT_0 + 1)
        {
            /* Join the new interfaces and advertise again */
            NotifyAddrChange(&ChangeHandle, &Change);
            if (Listen(Registration, Handles[2]))
            {
                Sent = Registration->Announced ? 3 : 0;
                Due = GetTickCount64();
            }
        }
        else if (Wait != WAIT_TIMEOUT)
        {
            Status = GetLastError();
        }
    }

    if (Change.hEvent)
        CancelIPChangeNotify(&Change);

    AcquireSRWLockExclusive(&RegistrationLock);
    RemoveEntryList(&Registration->Entry);
    ReleaseSRWLockExclusive(&RegistrationLock);

    if (Registration->Announced)
    {
        Multicast(Registration, MdnsGoodbye);
        Complete(Registration->StopCallback, Registration->StopContext, ERROR_SUCCESS,
                 Registration->Instance);
    }
    else
    {
        Complete(Registration->Callback, Registration->Context,
                 Status == ERROR_SUCCESS ? ERROR_CANCELLED : Status, NULL);
    }

    if (Registration->Socket != INVALID_SOCKET)
        closesocket(Registration->Socket);
    if (Handles[1])
        CloseHandle(Handles[1]);
    if (Handles[2])
        CloseHandle(Handles[2]);
    if (WsaStarted)
        WSACleanup();
    FreeRegistration(Registration);
    FreeLibraryAndExitThread(Module, 0);
}

static BOOL
ValidRequest(PDNS_SERVICE_REGISTER_REQUEST Request)
{
    return Request && Request->pServiceInstance &&
           Request->pServiceInstance->pszInstanceName && Request->pRegisterCompletionCallback;
}

DWORD WINAPI
DnsServiceRegister(PDNS_SERVICE_REGISTER_REQUEST pRequest, PDNS_SERVICE_CANCEL pCancel)
{
    static const unsigned char Any[4];
    PREGISTRATION Registration;
    MDNS_SERVICE Service;
    HANDLE Thread;

    if (!ValidRequest(pRequest) || !pRequest->pServiceInstance->pszHostName)
        return ERROR_INVALID_PARAMETER;

    /* TODO: unicast DNS registration */
    if (pRequest->unicastEnabled)
        return ERROR_CALL_NOT_IMPLEMENTED;

    Registration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Registration));
    if (!Registration)
        return ERROR_NOT_ENOUGH_MEMORY;

    Registration->Instance = CopyInstance(pRequest->pServiceInstance);
    Registration->Requested = CopyString(pRequest->pServiceInstance->pszInstanceName);
    Registration->StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Registration->Instance || !Registration->Requested || !Registration->StopEvent ||
        !InitService(Registration))
    {
        FreeRegistration(Registration);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    Service = Registration->Service;
    if (!Service.Ip4)
        Service.Ip4 = Any;
    if (!MdnsCheckService(&Service, MDNS_MAX_MESSAGE - RENAME_ROOM))
    {
        FreeRegistration(Registration);
        return ERROR_INVALID_PARAMETER;
    }

    Registration->Callback = pRequest->pRegisterCompletionCallback;
    Registration->Context = pRequest->pQueryContext;
    Registration->InterfaceIndex = pRequest->InterfaceIndex;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            (PCWSTR)RegistrationThread, &Registration->Module))
    {
        FreeRegistration(Registration);
        return GetLastError();
    }

    AcquireSRWLockExclusive(&RegistrationLock);
    if (NameInUse(Registration) && !RenameToUnused(Registration))
    {
        ReleaseSRWLockExclusive(&RegistrationLock);
        FreeLibrary(Registration->Module);
        FreeRegistration(Registration);
        return DNS_ERROR_RECORD_ALREADY_EXISTS;
    }
    Registration->Id = (PVOID)++NextId;
    InsertTailList(&Registrations, &Registration->Entry);
    if (pCancel)
        pCancel->reserved = Registration->Id;
    Thread = CreateThread(NULL, 0, RegistrationThread, Registration, 0, NULL);
    if (!Thread)
        RemoveEntryList(&Registration->Entry);
    ReleaseSRWLockExclusive(&RegistrationLock);

    if (!Thread)
    {
        FreeLibrary(Registration->Module);
        FreeRegistration(Registration);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CloseHandle(Thread);
    return DNS_REQUEST_PENDING;
}

typedef struct _NOT_FOUND
{
    PDNS_SERVICE_REGISTER_COMPLETE Callback;
    PVOID Context;
    HMODULE Module;
} NOT_FOUND, *PNOT_FOUND;

static DWORD WINAPI
ReportNotFound(PVOID Parameter)
{
    PNOT_FOUND NotFound = Parameter;
    HMODULE Module = NotFound->Module;

    Complete(NotFound->Callback, NotFound->Context, DNS_ERROR_RECORD_DOES_NOT_EXIST, NULL);
    HeapFree(GetProcessHeap(), 0, NotFound);
    FreeLibraryAndExitThread(Module, 0);
}

DWORD WINAPI
DnsServiceDeRegister(PDNS_SERVICE_REGISTER_REQUEST pRequest, PDNS_SERVICE_CANCEL pCancel)
{
    DWORD Status = ERROR_NOT_FOUND;
    PREGISTRATION Registration;
    PNOT_FOUND NotFound;
    PLIST_ENTRY Entry;
    HANDLE Thread;

    UNREFERENCED_PARAMETER(pCancel);

    if (!ValidRequest(pRequest))
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&RegistrationLock);
    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        if (Registration->Announced && !Registration->StopCallback &&
            !_wcsicmp(Registration->Instance->pszInstanceName,
                      pRequest->pServiceInstance->pszInstanceName))
        {
            Registration->StopCallback = pRequest->pRegisterCompletionCallback;
            Registration->StopContext = pRequest->pQueryContext;
            SetEvent(Registration->StopEvent);
            Status = DNS_REQUEST_PENDING;
            break;
        }
    }
    ReleaseSRWLockExclusive(&RegistrationLock);
    if (Status == DNS_REQUEST_PENDING)
        return Status;

    NotFound = HeapAlloc(GetProcessHeap(), 0, sizeof(*NotFound));
    if (!NotFound)
        return ERROR_NOT_ENOUGH_MEMORY;
    NotFound->Callback = pRequest->pRegisterCompletionCallback;
    NotFound->Context = pRequest->pQueryContext;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            (PCWSTR)ReportNotFound, &NotFound->Module))
    {
        HeapFree(GetProcessHeap(), 0, NotFound);
        return GetLastError();
    }
    Thread = CreateThread(NULL, 0, ReportNotFound, NotFound, 0, NULL);
    if (!Thread)
    {
        FreeLibrary(NotFound->Module);
        HeapFree(GetProcessHeap(), 0, NotFound);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CloseHandle(Thread);
    return DNS_REQUEST_PENDING;
}

DWORD WINAPI
DnsServiceRegisterCancel(PDNS_SERVICE_CANCEL pCancelHandle)
{
    DWORD Status = ERROR_NOT_FOUND;
    PREGISTRATION Registration;
    PLIST_ENTRY Entry;

    if (!pCancelHandle)
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&RegistrationLock);
    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        if (Registration->Id == pCancelHandle->reserved)
        {
            if (!Registration->Announced && !Registration->Cancelled)
            {
                Registration->Cancelled = TRUE;
                SetEvent(Registration->StopEvent);
            }
            Status = ERROR_SUCCESS;
            break;
        }
    }
    ReleaseSRWLockExclusive(&RegistrationLock);
    return Status;
}
