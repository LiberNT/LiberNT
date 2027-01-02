/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of interfaces of a socket, and the choice of one by its index or an address
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "helper.h"

static INT List(PVOID Context, LPWSAOVERLAPPED Overlapped, PVOID Output, DWORD Room, PDWORD Returned, PBOOL NeedsCompletion)
{
    return WSHIoctl(Context, 1, NULL, NULL, SIO_GET_INTERFACE_LIST, NULL, 0, Output, Room, Returned, Overlapped, NULL, NeedsCompletion);
}

static BOOL IsAddress(const SOCKADDR_IN *Address, ULONG Expected)
{
    SOCKADDR_IN Wanted = { .sin_family = AF_INET, .sin_addr.s_addr = Expected };

    return !memcmp(Address, &Wanted, sizeof(Wanted));
}

static BOOL IsNothing(const sockaddr_gen *Address)
{
    static const sockaddr_gen Nothing;

    return !memcmp(Address, &Nothing, sizeof(Nothing));
}

static void CheckContents(PVOID Context)
{
    INTERFACE_INFO Infos[4];
    DWORD Returned = 0;
    BOOL Completion;

    memset(Infos, 0xcc, sizeof(Infos));
    HOST_CHECK(List(Context, NULL, Infos, sizeof(Infos), &Returned, &Completion) == NO_ERROR);
    HOST_CHECK(Returned == 3 * sizeof(Infos[0]) && !Completion);
    HOST_CHECK(Infos[0].iiFlags == (IFF_UP | IFF_LOOPBACK | IFF_MULTICAST));
    HOST_CHECK(IsAddress(&Infos[0].iiAddress.AddressIn, NET4(127u, 0, 0, 1)));
    HOST_CHECK(IsAddress(&Infos[0].iiNetmask.AddressIn, NET4(255u, 0, 0, 0)));
    HOST_CHECK(IsNothing(&Infos[0].iiBroadcastAddress));
    HOST_CHECK(Infos[1].iiFlags == (IFF_UP | IFF_LOOPBACK | IFF_MULTICAST));
    HOST_CHECK(IsAddress(&Infos[1].iiAddress.AddressIn, NET4(127u, 0, 1, 5)));
    HOST_CHECK(Infos[2].iiFlags == (IFF_UP | IFF_BROADCAST | IFF_MULTICAST));
    HOST_CHECK(IsAddress(&Infos[2].iiAddress.AddressIn, NET4(192u, 0, 2, 1)));
    HOST_CHECK(IsAddress(&Infos[2].iiNetmask.AddressIn, NET4(255u, 255, 255, 192)));
    HOST_CHECK(IsAddress(&Infos[2].iiBroadcastAddress.AddressIn, INADDR_BROADCAST));
    HOST_CHECK(*(UCHAR *)&Infos[3] == 0xcc);

    CardState = IfOperStatusDown;
    HOST_CHECK(List(Context, NULL, Infos, sizeof(Infos), &Returned, &Completion) == NO_ERROR);
    HOST_CHECK(Infos[2].iiFlags == (IFF_BROADCAST | IFF_MULTICAST));
    CardState = IfOperStatusUp;
}

static void CheckRoom(PVOID Context)
{
    INTERFACE_INFO Infos[3];
    WSAOVERLAPPED Overlapped = { 0 };
    DWORD Returned;
    BOOL Completion;
    unsigned i;

    for (i = 0; i < 3; i++)
    {
        Returned = 0xdead;
        memset(Infos, 0xcc, sizeof(Infos));
        HOST_CHECK(List(Context, NULL, Infos, i * sizeof(Infos[0]), &Returned, &Completion) == WSAEFAULT && !Returned);
        HOST_CHECK(*(UCHAR *)Infos == 0xcc);
    }
    HOST_CHECK(List(Context, NULL, Infos, sizeof(Infos) - 1, &Returned, &Completion) == WSAEFAULT && !Returned);
    HOST_CHECK(List(Context, NULL, NULL, sizeof(Infos), &Returned, &Completion) == WSAEFAULT && !Returned);
    HOST_CHECK(List(Context, &Overlapped, Infos, sizeof(Infos), &Returned, &Completion) == NO_ERROR);
    HOST_CHECK(Returned == sizeof(Infos) && Completion);

    TableError = ERROR_NOT_FOUND;
    HOST_CHECK(List(Context, NULL, Infos, sizeof(Infos), &Returned, &Completion) == WSAENETDOWN && !Returned);
    HOST_CHECK(Set(Context, IPPROTO_IP, IP_MULTICAST_IF, NET4(127u, 0, 0, 1)) == WSAENETDOWN);
    TableError = NO_ERROR;
}

static void CheckSelectors(PVOID Context)
{
    const struct { ULONG Selector; INT Error; ULONG Index; } Rows[] =
    {
        { 0, NO_ERROR, 0 },
        { NET4(0u, 0, 0, 1), NO_ERROR, 1 },
        { NET4(0u, 0, 0, 3), NO_ERROR, 3 },
        { NET4(0u, 0, 0, 4), NO_ERROR, 4 },
        { NET4(0u, 0, 0, 2), WSAEINVAL, 0 },
        { NET4(0u, 255, 255, 255), WSAEINVAL, 0 },
        { NET4(127u, 0, 1, 5), NO_ERROR, 1 },
        { NET4(192u, 0, 2, 1), NO_ERROR, 3 },
        { NET4(192u, 0, 2, 7), WSAEADDRNOTAVAIL, 0 },
        { NET4(1u, 0, 0, 0), WSAEADDRNOTAVAIL, 0 }
    };
    ULONG Index;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        Index = 0xdead;
        HOST_CHECK_MSG(SelectInterface(Rows[i].Selector, &Index) == Rows[i].Error && Index == Rows[i].Index, "row %u", i);
        HOST_CHECK_MSG(Set(Context, IPPROTO_IP, IP_MULTICAST_IF, Rows[i].Selector) == Rows[i].Error, "row %u", i);
    }
}

int main(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Context6 = Open(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    INTERFACE_INFO Infos[4];
    DWORD Returned;
    BOOL Completion;

    CheckContents(Context);
    CheckRoom(Context);
    CheckSelectors(Context);
    HOST_CHECK(List(Context6, NULL, Infos, sizeof(Infos), &Returned, &Completion) == WSAEINVAL && !Returned);
    Close(Context6);
    Close(Context);
    HOST_CHECK(OpenTables == 0 && OpenHandles == 0);
    puts("the interfaces are listed and selected as Winsock names them");
    return HOST_CHECK_DONE();
}
