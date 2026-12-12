# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that SIO_ADDRESS_LIST_SORT resolves each destination with one kernel best-route query
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "dll/win32/wshtcpip/wshtcpip.c").read_text()
first = source.index("typedef struct _WSH_SORT_ENTRY")
sort = source[first:source.index("/* A connection option goes", first)]

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define __cdecl
#define TRUE 1
#define FALSE 0
#define NO_ERROR 0
#define WSAEFAULT 10014
#define WSAEINVAL 10022
#define WSAENOBUFS 10055
#define AF_INET 2
#define AF_INET6 23
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define FIELD_OFFSET(t, f) ((long)offsetof(t, f))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define GetProcessHeap() NULL
#define HeapAlloc(h, f, n) malloc(n)
#define HeapFree(h, f, p) free(p)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NETWORK_UNREACHABLE ((NTSTATUS)0xC000023C)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define OBJ_CASE_INSENSITIVE 0x40
#define SYNCHRONIZE 0x00100000
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define IOCTL_IP_GET_BEST_SOURCE 0x0012000c
#define IOCTL_IP6_GET_BEST_ROUTE 0x00120020
#include <stddef.h>
#include <wchar.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef wchar_t WCHAR;
typedef uint32_t ULONG, DWORD, *LPDWORD, NET_IFINDEX;
typedef int32_t INT, NTSTATUS;
typedef void VOID, *PVOID, *LPVOID, *HANDLE, **PHANDLE;
typedef const WCHAR *PCWSTR;
typedef union { uint64_t Value; } NET_LUID;
typedef struct { union { UCHAR Byte[16]; USHORT Word[8]; } u; } IN6_ADDR;
typedef struct { uint32_t S_addr; } IN_ADDR;
typedef struct { USHORT sa_family; char sa_data[14]; } SOCKADDR, *LPSOCKADDR;
typedef struct { USHORT sin_family; USHORT sin_port; IN_ADDR sin_addr; char sin_zero[8]; } SOCKADDR_IN, *PSOCKADDR_IN;
typedef struct { USHORT sin6_family; USHORT sin6_port; ULONG sin6_flowinfo; IN6_ADDR sin6_addr; ULONG sin6_scope_id; } SOCKADDR_IN6, *PSOCKADDR_IN6;
typedef union { SOCKADDR_IN Ipv4; SOCKADDR_IN6 Ipv6; USHORT si_family; } SOCKADDR_INET;
typedef struct { LPSOCKADDR lpSockaddr; INT iSockaddrLength; } SOCKET_ADDRESS;
typedef struct { INT iAddressCount; SOCKET_ADDRESS Address[1]; } SOCKET_ADDRESS_LIST, *PSOCKET_ADDRESS_LIST;
typedef struct { NET_IFINDEX InterfaceIndex; } MIB_IPFORWARD_ROW2, *PMIB_IPFORWARD_ROW2;
typedef struct { USHORT Length, MaximumLength; const WCHAR *Buffer; } UNICODE_STRING;
typedef struct { const UNICODE_STRING *ObjectName; ULONG Attributes; } OBJECT_ATTRIBUTES;
typedef struct { NTSTATUS Status; uintptr_t Information; } IO_STATUS_BLOCK;
typedef struct { ULONG Destination, InterfaceIndex, Source, NextHop; } IP_BEST_SOURCE;
typedef struct
{
    UCHAR Destination[16];
    ULONG ScopeId, InterfaceIndex;
    UCHAR Source[16], Prefix[16];
    ULONG PrefixLength;
    UCHAR NextHop[16];
    ULONG Metric, Protocol, Origin;
} IP6_BEST_ROUTE;
#define IN6_IS_ADDR_UNSPECIFIED(a) (!memcmp((a), &Unspecified, 16))
#define IN6_IS_ADDR_LOOPBACK(a) (!memcmp((a), &Loopback, 16))
#define IN6_IS_ADDR_MULTICAST(a) ((a)->u.Byte[0] == 0xff)
#define IN6_IS_ADDR_LINKLOCAL(a) ((a)->u.Byte[0] == 0xfe && ((a)->u.Byte[1] & 0xc0) == 0x80)
#define IN6_IS_ADDR_SITELOCAL(a) ((a)->u.Byte[0] == 0xfe && ((a)->u.Byte[1] & 0xc0) == 0xc0)
#define IN6_IS_ADDR_V4MAPPED(a) (!memcmp((a), &V4Mapped, 12))
#define InitializeObjectAttributes(o, n, a, r, s) ((o)->ObjectName = (n), (o)->Attributes = (a))
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), s }
static const IN6_ADDR Unspecified, Loopback = {{{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1}}};
static const IN6_ADDR V4Mapped = {{{0,0,0,0,0,0,0,0,0,0,0xff,0xff}}};
static const IN6_ADDR Global6 = {{{0x20,0x01,0x0d,0xb8,0,0,0,0,0,0,0,0,0,0,0,5}}};
static const IN6_ADDR Source6 = {{{0x20,0x01,0x0d,0xb8,0,0,0,0,0,0,0,0,0,0,0,1}}};
static const IN6_ADDR Dead6 = {{{0x20,0x01,0x0d,0xb8,0xde,0xad,0,0,0,0,0,0,0,0,0,1}}};
static const IN6_ADDR Link6 = {{{0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,9}}};
static const IN6_ADDR LinkSource6 = {{{0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,1}}};
static const UCHAR Remote4[4] = {192, 0, 2, 10}, Local4[4] = {192, 0, 2, 1};
static unsigned Opens, Closes, Ioctls, BestRoute2Calls;
static int Resolve(const IN6_ADDR *Destination, IN6_ADDR *Source, ULONG *Index)
{
    if (!memcmp(Destination, &Global6, 16) || !memcmp(Destination, &Link6, 16))
    {
        *Source = memcmp(Destination, &Link6, 16) ? Source6 : LinkSource6;
        *Index = 3;
        return 1;
    }
    return 0;
}
static int Resolve4(const UCHAR *Destination, UCHAR *Source, ULONG *Index)
{
    if (memcmp(Destination, Remote4, 4))
        return 0;
    memcpy(Source, Local4, 4);
    *Index = 2;
    return 1;
}
static void RtlInitUnicodeString(UNICODE_STRING *String, PCWSTR Source)
{
    String->Buffer = Source;
}
static NTSTATUS NtOpenFile(PHANDLE Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Iosb,
                           ULONG Share, ULONG Options)
{
    (void)Access; (void)Attributes; (void)Iosb; (void)Share; (void)Options;
    Opens++;
    *Handle = (HANDLE)(uintptr_t)(0x100 + Opens);
    return STATUS_SUCCESS;
}
static NTSTATUS NtClose(HANDLE Handle)
{
    assert(Handle != NULL);
    Closes++;
    return STATUS_SUCCESS;
}
static NTSTATUS NtDeviceIoControlFile(HANDLE Handle, HANDLE Event, PVOID Apc, PVOID Context, IO_STATUS_BLOCK *Iosb,
                                      ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    (void)Event; (void)Apc; (void)Context; (void)Iosb;
    assert(Handle != NULL && Input == Output);
    Ioctls++;
    if (Code == IOCTL_IP_GET_BEST_SOURCE)
    {
        IP_BEST_SOURCE *Query = Input;

        assert(InputLength == sizeof(*Query) && OutputLength == sizeof(*Query));
        return Resolve4((const UCHAR *)&Query->Destination, (UCHAR *)&Query->Source, &Query->InterfaceIndex) ?
               STATUS_SUCCESS : STATUS_NETWORK_UNREACHABLE;
    }
    if (Code == IOCTL_IP6_GET_BEST_ROUTE)
    {
        IP6_BEST_ROUTE *Query = Input;

        assert(InputLength == sizeof(*Query) && OutputLength == sizeof(*Query));
        return Resolve((const IN6_ADDR *)Query->Destination, (IN6_ADDR *)Query->Source, &Query->InterfaceIndex) ?
               STATUS_SUCCESS : STATUS_NETWORK_UNREACHABLE;
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}
typedef DWORD (*PGET_BEST_ROUTE2)(NET_LUID *, NET_IFINDEX, const SOCKADDR_INET *, const SOCKADDR_INET *, ULONG,
                                  PMIB_IPFORWARD_ROW2, SOCKADDR_INET *);
static DWORD FakeGetBestRoute2(NET_LUID *Luid, NET_IFINDEX Index, const SOCKADDR_INET *Source,
                               const SOCKADDR_INET *Destination, ULONG Options, PMIB_IPFORWARD_ROW2 Route,
                               SOCKADDR_INET *Best)
{
    (void)Luid; (void)Index; (void)Source; (void)Options;
    BestRoute2Calls++;
    memset(Best, 0, sizeof(*Best));
    if (Destination->si_family == AF_INET)
    {
        Best->Ipv4.sin_family = AF_INET;
        return Resolve4((const UCHAR *)&Destination->Ipv4.sin_addr, (UCHAR *)&Best->Ipv4.sin_addr,
                        &Route->InterfaceIndex) ? NO_ERROR : 1231;
    }
    Best->Ipv6.sin6_family = AF_INET6;
    return Resolve(&Destination->Ipv6.sin6_addr, &Best->Ipv6.sin6_addr, &Route->InterfaceIndex) ? NO_ERROR : 1231;
}
static PGET_BEST_ROUTE2 WshGetBestRoute2(void)
{
    return FakeGetBestRoute2;
}
""" + sort + r"""
typedef struct
{
    SOCKET_ADDRESS_LIST List;
    SOCKET_ADDRESS Extra[3];
    SOCKADDR_IN6 Addresses[4];
} SORT_BUFFER;

static void Set(SOCKADDR_IN6 *Address, const IN6_ADDR *Bytes)
{
    memset(Address, 0, sizeof(*Address));
    Address->sin6_family = AF_INET6;
    Address->sin6_addr = *Bytes;
}

int main(void)
{
    static SORT_BUFFER Input, Output;
    IN6_ADDR Mapped = V4Mapped;
    SOCKADDR_IN6 *Sorted[4];
    DWORD Returned = 0;
    INT Index;

    memcpy(&Mapped.u.Byte[12], Remote4, 4);
    Set(&Input.Addresses[0], &Dead6);
    Set(&Input.Addresses[1], &Mapped);
    Set(&Input.Addresses[2], &Link6);
    Set(&Input.Addresses[3], &Global6);
    Input.List.iAddressCount = 4;
    for (Index = 0; Index < 4; Index++)
    {
        Input.List.Address[Index].lpSockaddr = (LPSOCKADDR)&Input.Addresses[Index];
        Input.List.Address[Index].iSockaddrLength = sizeof(SOCKADDR_IN6);
    }

    assert(WSHIoctl_AddressListSort(&Input, sizeof(Input), &Output, sizeof(Output), &Returned) == NO_ERROR);
    assert(Output.List.iAddressCount == 4);
    for (Index = 0; Index < 4; Index++)
        Sorted[Index] = (SOCKADDR_IN6 *)Output.List.Address[Index].lpSockaddr;
    assert(!memcmp(&Sorted[0]->sin6_addr, &Link6, 16) && Sorted[0]->sin6_scope_id == 3);
    assert(!memcmp(&Sorted[1]->sin6_addr, &Global6, 16) && Sorted[1]->sin6_scope_id == 0);
    assert(!memcmp(&Sorted[2]->sin6_addr, &Mapped, 16));
    assert(!memcmp(&Sorted[3]->sin6_addr, &Dead6, 16));

    assert(BestRoute2Calls == 0);
    assert(Ioctls == 4);
    assert(Opens <= 2 && Closes == Opens);
    puts("address list sort resolves each destination with one kernel query");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "address-list-sort"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-missing-field-initializers",
                    "-x", "c", "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
