/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Winsock helper for TCP/IP on top of a transport that writes down what it is asked
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/wshtcpip/interfaces.c"
#include "dll/win32/wshtcpip/helper.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <nspapi.h>
#include <string.h>

#define ADDRESS_HANDLE ((HANDLE)0x20)
#define CONNECTION_HANDLE ((HANDLE)0x30)
#define MEMBERSHIP_HANDLE ((HANDLE)0x40)
#define ROUTE_HANDLE ((HANDLE)0x50)
#define NET4(a, b, c, d) htonl((a) << 24 | (b) << 16 | (c) << 8 | (d))

/* What reached the transport, the newest request last */
typedef struct
{
    HANDLE Handle;
    ULONG Type, Id, Entity, Size;
    UCHAR Data[64];
} SENT;

static SENT Sent[16];
static unsigned SentCount, OpenHandles, MembershipCount;
static IP_MEMBERSHIP_REQUEST Membership;
static BOOL Refuse;
static DWORD LastError;

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    return flags & HEAP_ZERO_MEMORY ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, PVOID p)
{
    free(p);
    return TRUE;
}

BOOLEAN NTAPI RtlCreateUnicodeString(PUNICODE_STRING Target, PCWSTR Source)
{
    Target->Length = (USHORT)(wcslen(Source) * sizeof(WCHAR));
    Target->MaximumLength = Target->Length + sizeof(WCHAR);
    Target->Buffer = malloc(Target->MaximumLength);
    memcpy(Target->Buffer, Source, Target->MaximumLength);
    return TRUE;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

BOOL WINAPI DisableThreadLibraryCalls(HMODULE Module)
{
    return TRUE;
}

void *WINAPI HeapReAlloc(HANDLE heap, DWORD flags, PVOID p, SIZE_T size)
{
    return realloc(p, size);
}

/* The addresses of the machine: a card with index 3 that has two, one of them not checked yet, and the loopback with index 1 */
static unsigned OpenTables;
static ULONG TableError, CardState = IfOperStatusUp;

static void AddAddress(PMIB_UNICASTIPADDRESS_TABLE Table, ULONG Interface, ULONG Address, UCHAR Prefix, NL_DAD_STATE State)
{
    MIB_UNICASTIPADDRESS_ROW *Row = &Table->Table[Table->NumEntries++];

    Row->Address.si_family = AF_INET;
    Row->Address.Ipv4.sin_addr.s_addr = Address;
    Row->InterfaceIndex = Interface;
    Row->OnLinkPrefixLength = Prefix;
    Row->DadState = State;
}

DWORD WINAPI GetUnicastIpAddressTable(ADDRESS_FAMILY Family, PMIB_UNICASTIPADDRESS_TABLE *Table)
{
    assert(Family == AF_INET);
    if (TableError)
        return TableError;
    *Table = calloc(1, sizeof(**Table) + 3 * sizeof((*Table)->Table[0]));
    AddAddress(*Table, 3, NET4(192u, 0, 2, 7), 24, IpDadStateTentative);
    AddAddress(*Table, 3, NET4(192u, 0, 2, 1), 26, IpDadStatePreferred);
    AddAddress(*Table, 1, NET4(127u, 0, 1, 5), 24, IpDadStateDeprecated);
    AddAddress(*Table, 1, NET4(127u, 0, 0, 1), 8, IpDadStatePreferred);
    OpenTables++;
    return NO_ERROR;
}

void WINAPI FreeMibTable(void *Table)
{
    OpenTables--;
    free(Table);
}

/* Interface 4 is a card that waits for its first address */
DWORD WINAPI GetIpInterfaceEntry(PMIB_IPINTERFACE_ROW Row)
{
    assert(Row->Family == AF_INET && !Row->InterfaceLuid.Value);
    return Row->InterfaceIndex == 1 || Row->InterfaceIndex == 3 || Row->InterfaceIndex == 4 ? NO_ERROR : ERROR_NOT_FOUND;
}

DWORD WINAPI GetIfEntry2(MIB_IF_ROW2 *Row)
{
    assert(Row->InterfaceIndex == 1 || Row->InterfaceIndex == 3);
    Row->Type = Row->InterfaceIndex == 1 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Row->OperStatus = Row->InterfaceIndex == 1 ? IfOperStatusUp : CardState;
    return NO_ERROR;
}

DWORD WINAPI ConvertLengthToIpv4Mask(ULONG Length, ULONG *Mask)
{
    *Mask = Length ? htonl(MAXULONG << (32 - Length)) : 0;
    return NO_ERROR;
}

DWORD WINAPI GetLastError(void)
{
    return LastError;
}

BOOL WINAPI DeviceIoControl(HANDLE Handle, DWORD Code, PVOID Request, DWORD Size, PVOID Output, DWORD OutputSize, PDWORD Returned,
                            LPOVERLAPPED Overlapped)
{
    PTCP_REQUEST_SET_INFORMATION_EX Info = Request;
    SENT *New = &Sent[SentCount % ARRAYSIZE(Sent)];

    *Returned = 0;
    if (Code == IOCTL_IP_CHANGE_MEMBERSHIP)
    {
        assert(Handle == MEMBERSHIP_HANDLE && Size == sizeof(Membership));
        Membership = *(IP_MEMBERSHIP_REQUEST *)Request;
        MembershipCount++;
        return !Refuse;
    }
    if (Code == IOCTL_LIBERNT_TCP_IS_MPTCP)
    {
        assert(Handle == CONNECTION_HANDLE && OutputSize == sizeof(INT));
        *(INT *)Output = 1;
        *Returned = sizeof(INT);
        return TRUE;
    }
    assert(Code == IOCTL_TCP_SET_INFORMATION_EX && Size == FIELD_OFFSET(TCP_REQUEST_SET_INFORMATION_EX, Buffer) + Info->BufferSize);
    assert(Info->BufferSize <= sizeof(New->Data) && Info->ID.toi_class == INFO_CLASS_PROTOCOL && !Info->ID.toi_entity.tei_instance);
    memset(New, 0, sizeof(*New));
    New->Handle = Handle;
    New->Type = Info->ID.toi_type;
    New->Id = Info->ID.toi_id;
    New->Entity = Info->ID.toi_entity.tei_entity;
    New->Size = Info->BufferSize;
    memcpy(New->Data, Info->Buffer, Info->BufferSize);
    SentCount++;
    return !Refuse;
}

static BOOL IsNamed(OBJECT_ATTRIBUTES *Attributes, PCWSTR Name)
{
    return Attributes->ObjectName->Length == wcslen(Name) * sizeof(WCHAR) && !wcscmp(Attributes->ObjectName->Buffer, Name);
}

static BOOL ForMembership;

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Iosb, ULONG Share,
                          ULONG Options)
{
    assert(IsNamed(Attributes, L"\\Device\\Ip") || IsNamed(Attributes, L"\\Device\\Ip6"));
    OpenHandles++;
    *Handle = ForMembership ? MEMBERSHIP_HANDLE : ROUTE_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    assert(Handle == MEMBERSHIP_HANDLE || Handle == ROUTE_HANDLE);
    OpenHandles--;
    return STATUS_SUCCESS;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    return NtClose(Handle) == STATUS_SUCCESS;
}

/* Nothing but the loopback can be reached */
NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, IO_STATUS_BLOCK *Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    IP6_BEST_ROUTE *Route = Input;

    assert(Handle == ROUTE_HANDLE);
    if (Code == IOCTL_IP6_GET_BEST_ROUTE && IN6_IS_ADDR_LOOPBACK((const IN6_ADDR *)Route->Destination))
    {
        memcpy(Route->Source, Route->Destination, sizeof(Route->Source));
        Route->InterfaceIndex = 1;
        return STATUS_SUCCESS;
    }
    return STATUS_NETWORK_UNREACHABLE;
}

DWORD WINAPI GetBestRoute2(NET_LUID *Luid, NET_IFINDEX Index, const SOCKADDR_INET *From, const SOCKADDR_INET *To, ULONG Options,
                              PMIB_IPFORWARD_ROW2 Route, SOCKADDR_INET *Source)
{
    if (To->si_family == AF_INET && To->Ipv4.sin_addr.s_addr == NET4(203u, 0, 113, 5))
        return ERROR_NETWORK_UNREACHABLE;
    memset(Source, 0, sizeof(*Source));
    Source->si_family = To->si_family;
    Source->Ipv4.sin_port = 0x1234;
    if (To->si_family == AF_INET)
        Source->Ipv4.sin_addr.s_addr = NET4(192u, 0, 2, 1);
    else
        Source->Ipv6.sin6_addr.u.Byte[15] = 1;
    return NO_ERROR;
}

/* Which string functions were called shows in what they answer */
NTSTATUS NTAPI RtlIpv4AddressToStringExW(const IN_ADDR *Address, USHORT Port, PWSTR String, PULONG Length)
{
    if (*Length < 5)
    {
        *Length = 5;
        return STATUS_INVALID_PARAMETER;
    }
    wcscpy(String, L"four");
    *Length = 5;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlIpv6AddressToStringExW(const IN6_ADDR *Address, ULONG Scope, USHORT Port, PWSTR String, PULONG Length)
{
    if (*Length < 4)
    {
        *Length = 4;
        return STATUS_INVALID_PARAMETER;
    }
    wcscpy(String, L"six");
    *Length = 4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlIpv4StringToAddressExW(PCWSTR String, BOOLEAN Strict, IN_ADDR *Address, PUSHORT Port)
{
    if (wcscmp(String, L"four"))
        return STATUS_INVALID_PARAMETER;
    Address->s_addr = NET4(192u, 0, 2, 1);
    *Port = htons(80);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlIpv6StringToAddressExW(PCWSTR String, IN6_ADDR *Address, PULONG Scope, PUSHORT Port)
{
    if (wcscmp(String, L"six"))
        return STATUS_INVALID_PARAMETER;
    memset(Address, 0, sizeof(*Address));
    Address->u.Byte[15] = 1;
    *Scope = 3;
    *Port = htons(80);
    return STATUS_SUCCESS;
}

static PVOID Open(INT Family, INT Type, INT Protocol)
{
    UNICODE_STRING Name = { 0 };
    PVOID Context = NULL;
    DWORD Events;

    if (WSHOpenSocket2(&Family, &Type, &Protocol, 0, 0, &Name, &Context, &Events) != NO_ERROR)
        return NULL;
    HeapFree(GetProcessHeap(), 0, Name.Buffer);
    return Context;
}

static void Bind(PVOID Context)
{
    HOST_CHECK(WSHNotify(Context, 1, ADDRESS_HANDLE, NULL, WSH_NOTIFY_BIND) == NO_ERROR);
}

static void Close(PVOID Context)
{
    HOST_CHECK(WSHNotify(Context, 1, NULL, NULL, WSH_NOTIFY_CLOSE) == NO_ERROR);
}

/* Without handles, as the provider calls before the socket is bound */
static INT Set(PVOID Context, INT Level, INT Name, ULONG Value)
{
    return WSHSetSocketInformation(Context, 1, NULL, NULL, Level, Name, (PCHAR)&Value, sizeof(Value));
}

static INT SetBound(PVOID Context, HANDLE Connection, INT Level, INT Name, ULONG Value)
{
    return WSHSetSocketInformation(Context, 1, ADDRESS_HANDLE, Connection, Level, Name, (PCHAR)&Value, sizeof(Value));
}

/* The value of an option, or its error with the sign changed */
static LONGLONG Get(PVOID Context, INT Level, INT Name)
{
    ULONG Value = 0;
    INT Length = sizeof(Value), Error;

    Error = WSHGetSocketInformation(Context, 1, NULL, NULL, Level, Name, (PCHAR)&Value, &Length);
    return Error ? -(LONGLONG)Error : (LONGLONG)Value;
}

static BOOL WasSent(unsigned Index, HANDLE Handle, ULONG Type, ULONG Id, const void *Data, ULONG Size)
{
    const SENT *Request = &Sent[Index];

    return Index < SentCount && Request->Handle == Handle && Request->Type == Type && Request->Id == Id && Request->Size == Size &&
           !memcmp(Request->Data, Data, Size);
}

static BOOL WasSentValue(unsigned Index, HANDLE Handle, ULONG Type, ULONG Id, ULONG Value)
{
    return WasSent(Index, Handle, Type, Id, &Value, sizeof(Value));
}
