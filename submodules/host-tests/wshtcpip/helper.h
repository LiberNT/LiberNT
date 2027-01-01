/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Winsock helper for TCP/IP on top of a transport that writes down what it is asked
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/wshtcpip/wshtcpip.c"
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

/* The only interfaces are the loopback with index 1 and a card with index 3 */
NTSTATUS openTcpFile(HANDLE *File, DWORD Access)
{
    OpenHandles++;
    *File = (HANDLE)0x10;
    return STATUS_SUCCESS;
}

void closeTcpFile(HANDLE File)
{
    OpenHandles--;
}

NTSTATUS tdiGetEntityIDSet(HANDLE File, TDIEntityID **Set, PDWORD Count)
{
    *Count = 2;
    *Set = calloc(*Count, sizeof(**Set));
    (*Set)[0].tei_entity = CL_TL_ENTITY;
    (*Set)[1].tei_entity = CL_NL_ENTITY;
    return STATUS_SUCCESS;
}

NTSTATUS tdiGetSetOfThings(HANDLE File, DWORD Class, DWORD Type, DWORD Id, DWORD Entity, DWORD Instance, DWORD Fixed, DWORD Size,
                           PVOID *Things, PDWORD Count)
{
    IPAddrEntry *Entries = calloc(2, sizeof(*Entries));

    assert(Entity == CL_NL_ENTITY && Id == IP_MIB_ADDRTABLE_ENTRY_ID && Size == sizeof(*Entries));
    Entries[0].iae_index = 1;
    Entries[0].iae_addr = NET4(127u, 0, 0, 1);
    Entries[1].iae_index = 3;
    Entries[1].iae_addr = NET4(192u, 0, 2, 1);
    *Things = Entries;
    *Count = 2;
    return STATUS_SUCCESS;
}

VOID tdiFreeThingSet(PVOID Things)
{
    free(Things);
}

INT WSHIoctl_GetInterfaceList(LPVOID Output, DWORD Length, LPDWORD Returned, LPBOOL NeedsCompletion)
{
    *Returned = 0;
    return NO_ERROR;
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
    assert(Code == IOCTL_TCP_SET_INFORMATION_EX && Size == sizeof(*Info) + Info->BufferSize);
    assert(Info->BufferSize <= sizeof(New->Data) && Info->ID.toi_class == INFO_CLASS_PROTOCOL);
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

static DWORD WINAPI BestRoute(NET_LUID *Luid, NET_IFINDEX Index, const SOCKADDR_INET *From, const SOCKADDR_INET *To, ULONG Options,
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

HMODULE WINAPI LoadLibraryW(PCWSTR Name)
{
    return (HMODULE)0x60;
}

FARPROC WINAPI GetProcAddress(HMODULE Module, PCSTR Name)
{
    assert(!strcmp(Name, "GetBestRoute2"));
    return (FARPROC)BestRoute;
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
