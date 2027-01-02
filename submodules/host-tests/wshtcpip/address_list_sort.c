/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that SIO_ADDRESS_LIST_SORT resolves each destination with one kernel best-route query
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/wshtcpip/helper.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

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

static unsigned RouteQueries;

DWORD WINAPI GetBestRoute2(NET_LUID *Luid, NET_IFINDEX Index, const SOCKADDR_INET *From, const SOCKADDR_INET *To, ULONG Options,
                           PMIB_IPFORWARD_ROW2 Route, SOCKADDR_INET *Source)
{
    RouteQueries++;
    return ERROR_NETWORK_UNREACHABLE;
}

static const IN6_ADDR V4Mapped = {{{0,0,0,0,0,0,0,0,0,0,0xff,0xff}}};
static const IN6_ADDR Global6 = {{{0x20,0x01,0x0d,0xb8,0,0,0,0,0,0,0,0,0,0,0,5}}};
static const IN6_ADDR Source6 = {{{0x20,0x01,0x0d,0xb8,0,0,0,0,0,0,0,0,0,0,0,1}}};
static const IN6_ADDR Dead6 = {{{0x20,0x01,0x0d,0xb8,0xde,0xad,0,0,0,0,0,0,0,0,0,1}}};
static const IN6_ADDR Link6 = {{{0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,9}}};
static const IN6_ADDR LinkSource6 = {{{0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,1}}};
static const UCHAR Remote4[4] = {192, 0, 2, 10}, Local4[4] = {192, 0, 2, 1};
static unsigned Opens, Closes, Ioctls;
static int Resolve(const IN6_ADDR *Destination, IN6_ADDR *Source, ULONG *Index)
{
    if (!memcmp(Destination, &Global6, 16) || !memcmp(Destination, &Link6, 16))
    {
        *Source = memcmp(Destination, &Link6, 16) == 0 ? LinkSource6 : Source6;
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

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Iosb,
                           ULONG Share, ULONG Options)
{
    (void)Access; (void)Attributes; (void)Iosb; (void)Share; (void)Options;
    Opens++;
    *Handle = (HANDLE)(uintptr_t)(0x100 + Opens);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    assert(Handle != NULL);
    Closes++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, IO_STATUS_BLOCK *Iosb,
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

    HOST_CHECK(SortDestinations(&Input, sizeof(Input), &Output, sizeof(Output), &Returned) == NO_ERROR);
    HOST_CHECK(Output.List.iAddressCount == 4);
    if (Output.List.iAddressCount != 4)
        return HOST_CHECK_DONE();
    for (Index = 0; Index < 4; Index++)
    {
        Sorted[Index] = (SOCKADDR_IN6 *)Output.List.Address[Index].lpSockaddr;
        HOST_CHECK(Sorted[Index] != NULL);
        if (!Sorted[Index])
            return HOST_CHECK_DONE();
    }
    HOST_CHECK(!memcmp(&Sorted[0]->sin6_addr, &Link6, 16) && Sorted[0]->sin6_scope_id == 3);
    HOST_CHECK(!memcmp(&Sorted[1]->sin6_addr, &Global6, 16) && Sorted[1]->sin6_scope_id == 0);
    HOST_CHECK(!memcmp(&Sorted[2]->sin6_addr, &Mapped, 16));
    HOST_CHECK(!memcmp(&Sorted[3]->sin6_addr, &Dead6, 16));

    HOST_CHECK(RouteQueries == 0);
    HOST_CHECK(Ioctls == 4);
    HOST_CHECK(Opens <= 2 && Closes == Opens);
    puts("address list sort resolves each destination with one kernel query");
    return HOST_CHECK_DONE();
}
