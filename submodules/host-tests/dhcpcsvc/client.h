/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The whole DHCP client over a clock, a network, a registry and an IP helper that a test controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostcrt.h>
#include <setjmp.h>
#include "base/services/dhcpcsvc/dhcp/alloc.c"
#include "base/services/dhcpcsvc/dhcp/hash.c"
#include "base/services/dhcpcsvc/dhcp/tables.c"
#include "base/services/dhcpcsvc/dhcp/options.c"
#include "base/services/dhcpcsvc/dhcp/retransmit.c"
#undef strlcpy
#include "base/services/dhcpcsvc/dhcp/compat.c"
#include "base/services/dhcpcsvc/dhcp/util.c"
#include "base/services/dhcpcsvc/dhcp/socket.c"
#include "base/services/dhcpcsvc/dhcp/dispatch.c"
#include "base/services/dhcpcsvc/dhcp/dhclient.c"
#include "base/services/dhcpcsvc/dhcp/api.c"
#include "base/services/dhcpcsvc/dhcp/adapter.c"
#include <hostcheck.h>
#include <hostkernel32.h>

unsigned int HostChecks, HostCheckFailures;

#define NIC_INDEX 7
#define NIC_NAME "{7A3C1D52-0B6E-4F7D-9C55-1D2E3F405162}"
#define NIC_SOCKET 5
#define NIC_CONTEXT 77
#define NIC_ADDRESS 0x0f02000a
#define SERVER_ADDRESS 0x0202000a
#define CLASS_KEY ((HKEY)(ULONG_PTR)0x100)
#define LINKAGE_KEY ((HKEY)(ULONG_PTR)0x101)
#define INTERFACE_KEY ((HKEY)(ULONG_PTR)0x102)
#define IP_DEVICE ((HANDLE)(ULONG_PTR)0x200)

enum { ESCAPE_IDLE = 1, ESCAPE_LIMIT };

static int AdapterEvent, InterfaceEvent, StopEvent, PacketEvent;
HANDLE hAdapterStateChangedEvent = &AdapterEvent;

static ULONGLONG ClockMs;
static ULONG RandomPick;
static int LockDepth;
static unsigned LockReleases, LeaseSignals, AdapterSignals, Warnings, Waits, LastWait, Reads;
static unsigned Discovers, Requests, AddressDeletes;
static jmp_buf Escape;

static MIB_IFROW Nic;
static DWORD DhcpEnabledValue = 1;
static const char *AppliedAddress = "10.0.2.15";

static ULONG LiveGateway, PublishedGateway, RouteLifetime, RouteCreates, RouteDeletes;
static DWORD RouteCreateError, RouteDeleteError;

ULONGLONG WINAPI GetTickCount64(VOID) { return ClockMs; }
DWORD WINAPI GetTickCount(VOID) { return (DWORD)ClockMs; }
ULONG NTAPI RtlRandom(PULONG Seed) { (void)Seed; return RandomPick; }

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { (void)Section; HOST_CHECK(LockDepth == 0); LockDepth++; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { (void)Section; HOST_CHECK(LockDepth == 1); LockDepth--; LockReleases++; }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { (void)Section; }
VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable) { (void)Variable; }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { (void)Variable; LeaseSignals++; }

ULONG __cdecl DbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    (void)Component;
    (void)Level;
    if (strstr(Format, "WARNING") || strstr(Format, "ERROR"))
        Warnings++;
    return 0;
}

BOOL WINAPI GetComputerNameA(LPSTR Name, LPDWORD Length)
{
    HOST_CHECK(*Length > 4);
    strcpy(Name, "host");
    *Length = 4;
    return TRUE;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name)
{
    (void)Security;
    (void)Name;
    HOST_CHECK(!Manual && !State);
    return &InterfaceEvent;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    *(int *)Event = 1;
    AdapterSignals += Event == &AdapterEvent;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == &InterfaceEvent || Handle == INTERFACE_KEY);
    return TRUE;
}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Events, BOOL All, DWORD Milliseconds)
{
    DWORD Index;

    HOST_CHECK(LockDepth == 0 && !All);
    Waits++;
    LastWait = Milliseconds;
    for (Index = 0; Index < Count; Index++)
    {
        if (!*(int *)Events[Index])
            continue;
        if (Events[Index] == &AdapterEvent || Events[Index] == &InterfaceEvent)
            *(int *)Events[Index] = 0;
        return WAIT_OBJECT_0 + Index;
    }
    if (Milliseconds == INFINITE)
        longjmp(Escape, ESCAPE_IDLE);
    ClockMs += Milliseconds;
    return WAIT_TIMEOUT;
}

int WSAAPI WSAStartup(WORD Version, LPWSADATA Data) { (void)Version; (void)Data; return 0; }
WSAEVENT WSAAPI WSACreateEvent(void) { return &PacketEvent; }
BOOL WSAAPI WSACloseEvent(WSAEVENT Event) { HOST_CHECK(Event == &PacketEvent); return TRUE; }
BOOL WSAAPI WSAResetEvent(WSAEVENT Event) { *(int *)Event = 0; return TRUE; }

int WSAAPI WSAEventSelect(SOCKET Socket, WSAEVENT Event, LONG Mask)
{
    HOST_CHECK(Socket == DhcpSocket && Event == &PacketEvent && Mask == (FD_READ | FD_CLOSE));
    return NO_ERROR;
}

SOCKET WSAAPI socket(int Family, int Type, int Protocol)
{
    HOST_CHECK(Family == AF_INET && Type == SOCK_DGRAM && Protocol == IPPROTO_UDP);
    return NIC_SOCKET;
}

int WSAAPI bind(SOCKET Socket, const struct sockaddr *Address, int Length)
{
    HOST_CHECK(Socket == NIC_SOCKET && Length == sizeof(struct sockaddr_in));
    HOST_CHECK(((const struct sockaddr_in *)Address)->sin_port == htons(LOCAL_PORT));
    return 0;
}

int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    HOST_CHECK(Socket == NIC_SOCKET && Length == sizeof(DWORD));
    if (Level == IPPROTO_IP)
        HOST_CHECK(Name == IP_UNICAST_IF && *(const DWORD *)Value == htonl(NIC_INDEX));
    return 0;
}

int WSAAPI recvfrom(SOCKET Socket, char *Buffer, int Length, int Flags, struct sockaddr *From, int *FromLength)
{
    (void)Buffer;
    (void)Length;
    (void)Flags;
    (void)From;
    (void)FromLength;
    HOST_CHECK(Socket == NIC_SOCKET && LockDepth == 1);
    Reads++;
    StopEvent = 1;
    return 0;
}

static const unsigned char *PacketOption(const struct dhcp_packet *Packet, unsigned char Code)
{
    const unsigned char *Option = Packet->options + 4;

    HOST_CHECK(!memcmp(Packet->options, DHCP_OPTIONS_COOKIE, 4));
    while (*Option != DHO_END && *Option != Code)
        Option += *Option == DHO_PAD ? 1 : 2 + Option[1];
    return *Option == Code ? Option + 2 : NULL;
}

static VOID CheckRequest(PDHCP_ADAPTER Adapter, const struct dhcp_packet *Packet, const struct sockaddr_in *To);

int WSAAPI sendto(SOCKET Socket, const char *Buffer, int Length, int Flags, const struct sockaddr *To, int ToLength)
{
    const struct dhcp_packet *Packet = (const struct dhcp_packet *)Buffer;
    PDHCP_ADAPTER Adapter = CONTAINING_RECORD(Packet, DHCP_ADAPTER, DhclientState.packet);
    const unsigned char *Type = PacketOption(Packet, DHO_DHCP_MESSAGE_TYPE);

    HOST_CHECK(Socket == NIC_SOCKET && Length >= BOOTP_MIN_LEN && Flags == 0 && ToLength == sizeof(struct sockaddr_in));
    HOST_CHECK(((const struct sockaddr_in *)To)->sin_port == htons(REMOTE_PORT));
    /* The answer comes to the socket all adapters share, and its adapter is looked up in the list */
    HOST_CHECK(AdapterFindInfo(&Adapter->DhclientInfo) == Adapter);
    HOST_CHECK(find_protocol_by_adapter(&Adapter->DhclientInfo) != NULL);
    if (Type && *Type == DHCPDISCOVER)
        Discovers++;
    else
    {
        HOST_CHECK(Type && *Type == DHCPREQUEST);
        CheckRequest(Adapter, Packet, (const struct sockaddr_in *)To);
        Requests++;
    }
    return Length;
}

LONG WINAPI RegOpenKeyA(HKEY Key, LPCSTR Path, PHKEY Result)
{
    *Result = Key == CLASS_KEY ? LINKAGE_KEY : CLASS_KEY;
    HOST_CHECK(Key == CLASS_KEY || (Key == HKEY_LOCAL_MACHINE && strstr(Path, "Control\\Class")));
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExA(HKEY Key, LPCSTR Path, DWORD Options, REGSAM Access, PHKEY Result)
{
    (void)Options;
    (void)Access;
    HOST_CHECK(Key == HKEY_LOCAL_MACHINE && strstr(Path, "Tcpip\\Parameters"));
    *Result = INTERFACE_KEY;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCreateKeyExA(HKEY Key, LPCSTR Path, DWORD Reserved, LPSTR Class, DWORD Options, REGSAM Access,
                            LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    (void)Reserved;
    (void)Class;
    (void)Security;
    HOST_CHECK(Disposition == NULL);
    return RegOpenKeyExA(Key, Path, Options, Access, Result);
}

LONG WINAPI RegCloseKey(HKEY Key) { HOST_CHECK(Key >= CLASS_KEY && Key <= INTERFACE_KEY); return ERROR_SUCCESS; }

LONG WINAPI RegQueryInfoKeyA(HKEY Key, LPSTR Class, LPDWORD ClassLength, LPDWORD Reserved, LPDWORD SubKeys,
                             LPDWORD SubKeyLength, LPDWORD Classes, LPDWORD Values, LPDWORD ValueLength,
                             LPDWORD DataLength, LPDWORD Security, PFILETIME Written)
{
    HOST_CHECK(Key == CLASS_KEY && !Class && !ClassLength && !Reserved && !Classes && !Values && !ValueLength &&
               !DataLength && !Security && !Written);
    *SubKeys = 1;
    *SubKeyLength = 4;
    return ERROR_SUCCESS;
}

LONG WINAPI RegEnumKeyA(HKEY Key, DWORD Index, LPSTR Name, DWORD Length)
{
    HOST_CHECK(Key == CLASS_KEY && Length > 4);
    if (Index)
        return ERROR_NO_MORE_ITEMS;
    strcpy(Name, "0000");
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExA(HKEY Key, LPCSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Length)
{
    DWORD Room = *Length;

    (void)Reserved;
    if (Key == LINKAGE_KEY && !strcmp(Name, "RootDevice"))
    {
        *Length = sizeof(NIC_NAME);
        if (Data && Room < sizeof(NIC_NAME))
            return ERROR_MORE_DATA;
        if (Data)
            memcpy(Data, NIC_NAME, sizeof(NIC_NAME));
        return ERROR_SUCCESS;
    }
    if (Key != INTERFACE_KEY || strcmp(Name, "EnableDHCP"))
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = REG_DWORD;
    memcpy(Data, &DhcpEnabledValue, sizeof(DWORD));
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Length)
{
    (void)Name;
    (void)Reserved;
    (void)Type;
    (void)Data;
    (void)Length;
    HOST_CHECK(Key == INTERFACE_KEY);
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExA(HKEY Key, LPCSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Length)
{
    struct in_addr Address;

    (void)Reserved;
    HOST_CHECK(Key == INTERFACE_KEY);
    if (!strcmp(Name, "DhcpDefaultGateway"))
    {
        HOST_CHECK(Type == REG_SZ && Length == strlen((const char *)Data) + 1 && inet_aton((const char *)Data, &Address));
        PublishedGateway = Address.s_addr;
    }
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteValueA(HKEY Key, LPCSTR Name)
{
    HOST_CHECK(Key == INTERFACE_KEY);
    if (!strcmp(Name, "DhcpDefaultGateway"))
        PublishedGateway = 0;
    return ERROR_SUCCESS;
}

PSTR NTAPI RtlIpv4AddressToStringA(const struct in_addr *Address, PSTR Text)
{
    const unsigned char *Byte = (const unsigned char *)Address;

    return Text + sprintf(Text, "%u.%u.%u.%u", Byte[0], Byte[1], Byte[2], Byte[3]);
}

DWORD WINAPI GetIfTable(PMIB_IFTABLE Table, PULONG Length, BOOL Order)
{
    (void)Order;
    HOST_CHECK(*Length >= sizeof(*Table));
    Table->dwNumEntries = 1;
    Table->table[0] = Nic;
    return NO_ERROR;
}

NETIO_STATUS NETIOAPI_API_ NotifyIpInterfaceChange(ADDRESS_FAMILY Family, PIPINTERFACE_CHANGE_CALLBACK Callback, PVOID Context,
                                                   BOOLEAN Initial, HANDLE *Notification)
{
    HOST_CHECK(Family == AF_INET && Callback == AdapterInterfaceChanged && Context == &InterfaceEvent && !Initial);
    *Notification = Context;
    return NO_ERROR;
}

NETIO_STATUS NETIOAPI_API_ NotifyUnicastIpAddressChange(ADDRESS_FAMILY Family, PUNICAST_IPADDRESS_CHANGE_CALLBACK Callback,
                                                        PVOID Context, BOOLEAN Initial, HANDLE *Notification)
{
    HOST_CHECK(Family == AF_INET && Callback == AdapterAddressChanged && Context == NULL && !Initial);
    *Notification = &InterfaceEvent;
    return NO_ERROR;
}

NETIO_STATUS NETIOAPI_API_ CancelMibChangeNotify2(HANDLE Notification) { HOST_CHECK(Notification == &InterfaceEvent); return NO_ERROR; }

DWORD WINAPI GetAdaptersInfo(PIP_ADAPTER_INFO Info, PULONG Length)
{
    HOST_CHECK(LockDepth == 0 && *Length >= sizeof(*Info));
    memset(Info, 0, sizeof(*Info));
    Info->Index = NIC_INDEX;
    strcpy(Info->IpAddressList.IpAddress.String, AppliedAddress);
    return NO_ERROR;
}

DWORD WINAPI DeleteIPAddress(ULONG Context) { HOST_CHECK(Context == NIC_CONTEXT); AddressDeletes++; return NO_ERROR; }

DWORD WINAPI CreateIpForwardEntry(PMIB_IPFORWARDROW Row)
{
    HOST_CHECK(Row->dwForwardIfIndex == NIC_INDEX && Row->dwForwardProto == MIB_IPPROTO_NETMGMT);
    HOST_CHECK(Row->dwForwardDest == 0 && Row->dwForwardMask == 0);
    RouteCreates++;
    if (!RouteCreateError)
        LiveGateway = Row->dwForwardNextHop;
    return RouteCreateError;
}

DWORD WINAPI DeleteIpForwardEntry(PMIB_IPFORWARDROW Row)
{
    RouteDeletes++;
    if (RouteDeleteError)
        return RouteDeleteError;
    if (LiveGateway != Row->dwForwardNextHop)
        return ERROR_NOT_FOUND;
    LiveGateway = 0;
    return NO_ERROR;
}

NETIO_STATUS NETIOAPI_API_ GetUnicastIpAddressTable(ADDRESS_FAMILY Family, PMIB_UNICASTIPADDRESS_TABLE *Table)
{
    HOST_CHECK(Family == AF_INET);
    *Table = calloc(1, sizeof(**Table));
    return NO_ERROR;
}

NETIO_STATUS NETIOAPI_API_ GetIpInterfaceEntry(PMIB_IPINTERFACE_ROW Row) { HOST_CHECK(Row->InterfaceIndex == NIC_INDEX); return ERROR_NOT_FOUND; }
VOID NETIOAPI_API_ FreeMibTable(PVOID Memory) { free(Memory); }

NTSTATUS NTAPI NtOpenFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb,
                          ULONG Share, ULONG Options)
{
    (void)Access;
    (void)Iosb;
    (void)Share;
    (void)Options;
    HOST_CHECK(!lstrcmpW(Attributes->ObjectName->Buffer, L"\\Device\\Ip"));
    *File = IP_DEVICE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    const IP4_ROUTE_INFO *Route = Input;

    (void)Output;
    (void)OutputLength;
    HOST_CHECK(File == IP_DEVICE && !Event && !Apc && !Context && Iosb);
    if (Code != IOCTL_IP_SET_ROUTE)
        return STATUS_NOT_SUPPORTED;
    HOST_CHECK(InputLength == sizeof(*Route) && Route->Index == NIC_INDEX);
    if (LiveGateway != Route->NextHop)
        return STATUS_NOT_FOUND;
    RouteLifetime = Route->ValidLifetime;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle) { HOST_CHECK(Handle == IP_DEVICE); return STATUS_SUCCESS; }

static VOID FreeTimers(struct timeout **List)
{
    struct timeout *Timer;

    while ((Timer = *List) != NULL)
    {
        *List = Timer->next;
        free(Timer);
    }
}

static VOID ResetClient(VOID)
{
    FreeTimers(&timeouts);
    FreeTimers(&free_timeouts);
    while (protocols)
        remove_protocol(protocols);
    if (!AdapterList.Flink)
    {
        init_client();
        Warnings = 0;
    }
    while (!IsListEmpty(&AdapterList))
        FreeAdapter(CONTAINING_RECORD(RemoveHeadList(&AdapterList), DHCP_ADAPTER, ListEntry));
    DhcpSocket = NIC_SOCKET;
    ClockMs = 1000000;
    RandomPick = 1000;
    DhcpEnabledValue = 1;
    AppliedAddress = "10.0.2.15";
    AdapterEvent = InterfaceEvent = StopEvent = PacketEvent = LockDepth = 0;
    LockReleases = LeaseSignals = AdapterSignals = Warnings = Waits = LastWait = Reads = 0;
    Discovers = Requests = AddressDeletes = 0;
    LiveGateway = PublishedGateway = RouteLifetime = RouteCreates = RouteDeletes = RouteCreateError = RouteDeleteError = 0;
    memset(&Nic, 0, sizeof(Nic));
    Nic.dwIndex = NIC_INDEX;
    Nic.dwType = MIB_IF_TYPE_ETHERNET;
    Nic.dwMtu = 1500;
    Nic.dwPhysAddrLen = 6;
    Nic.bPhysAddr[5] = 1;
    Nic.dwOperStatus = IF_OPER_STATUS_OPERATIONAL;
    MultiByteToWideChar(CP_ACP, 0, "\\DEVICE\\TCPIP_" NIC_NAME, -1, Nic.wszName, _countof(Nic.wszName));
}

/* An adapter in the list that holds the lease, as the client leaves it once the server has answered */
static PDHCP_ADAPTER BoundAdapter(struct client_lease *Lease, enum dhcp_state State)
{
    static ULONG Server = SERVER_ADDRESS;
    PDHCP_ADAPTER Adapter = calloc(1, sizeof(DHCP_ADAPTER));

    memset(Lease, 0, sizeof(*Lease));
    Lease->address.len = 4;
    memcpy(Lease->address.iabuf, &(ULONG){NIC_ADDRESS}, 4);
    Lease->options[DHO_DHCP_SERVER_IDENTIFIER].len = 4;
    Lease->options[DHO_DHCP_SERVER_IDENTIFIER].data = (u_int8_t *)&Server;
    Adapter->IfMib = Nic;
    Adapter->NteContext = NIC_CONTEXT;
    strcpy(Adapter->DhclientInfo.name, NIC_NAME);
    Adapter->DhclientInfo.rfdesc = Adapter->DhclientInfo.wfdesc = NIC_SOCKET;
    Adapter->DhclientInfo.hw_address.hlen = 6;
    Adapter->DhclientInfo.client = &Adapter->DhclientState;
    Adapter->DhclientState.config = &Adapter->DhclientConfig;
    Adapter->DhclientState.active = Lease;
    Adapter->DhclientState.state = State;
    Adapter->DhclientConfig.timeout = DHCP_PANIC_TIMEOUT;
    Adapter->DhclientConfig.reboot_timeout = DHCP_REBOOT_TIMEOUT;
    InsertTailList(&AdapterList, &Adapter->ListEntry);
    return Adapter;
}

static unsigned CountTimers(void (*Function)(void *))
{
    struct timeout *Timer;
    unsigned Found = 0;

    for (Timer = timeouts; Timer; Timer = Timer->next)
    {
        Found += Timer->func == Function;
        HOST_CHECK(Timer->next == NULL || Timer->when_ms <= Timer->next->when_ms);
    }
    return Found;
}
