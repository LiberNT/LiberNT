/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DeleteIpForwardEntry on the exact IPv4 route row
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>

static
BOOL
RouteExists(
    _In_ const MIB_IPFORWARDROW *Route)
{
    PMIB_IPFORWARDTABLE Table = NULL;
    ULONG Size = 0;
    DWORD Error;
    DWORD Index;
    BOOL Found = FALSE;

    Error = GetIpForwardTable(NULL, &Size, FALSE);
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return FALSE;
    Table = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Table == NULL)
        return FALSE;
    if (GetIpForwardTable(Table, &Size, FALSE) == NO_ERROR)
    {
        for (Index = 0; Index < Table->dwNumEntries && !Found; Index++)
        {
            const MIB_IPFORWARDROW *Row = &Table->table[Index];

            Found = Row->dwForwardDest == Route->dwForwardDest &&
                    Row->dwForwardMask == Route->dwForwardMask &&
                    Row->dwForwardIfIndex == Route->dwForwardIfIndex &&
                    Row->dwForwardNextHop == Route->dwForwardNextHop;
        }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Found;
}

static
VOID
TestMaskedRoutes(
    _In_ const MIB_IPFORWARDROW *Best)
{
    MIB_IPFORWARDROW Wide = {0};
    MIB_IPFORWARDROW Narrow;
    DWORD Error;

    Wide.dwForwardDest = inet_addr("203.0.113.0");
    Wide.dwForwardMask = inet_addr("255.255.255.0");
    Wide.dwForwardIfIndex = Best->dwForwardIfIndex;
    Wide.dwForwardNextHop = Best->dwForwardNextHop;
    Wide.dwForwardProto = MIB_IPPROTO_NETMGMT;
    Wide.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
    Wide.dwForwardMetric1 = Best->dwForwardMetric1;
    Narrow = Wide;
    Narrow.dwForwardMask = inet_addr("255.255.255.128");

    Error = CreateIpForwardEntry(&Wide);
    ok(Error == NO_ERROR, "Creating the /24 route returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    Error = CreateIpForwardEntry(&Narrow);
    ok(Error == NO_ERROR, "Creating the /25 route returned %lu\n", Error);
    if (Error != NO_ERROR)
    {
        DeleteIpForwardEntry(&Wide);
        return;
    }

    Error = DeleteIpForwardEntry(&Narrow);
    ok(Error == NO_ERROR, "Deleting the /25 route returned %lu\n", Error);
    ok(!RouteExists(&Narrow), "The /25 route is still present\n");
    ok(RouteExists(&Wide), "Deleting the /25 route removed the /24 route\n");

    Error = DeleteIpForwardEntry(&Wide);
    ok(Error == NO_ERROR, "Deleting the /24 route returned %lu\n", Error);
    ok(!RouteExists(&Wide), "The /24 route is still present\n");
    if (RouteExists(&Narrow))
        DeleteIpForwardEntry(&Narrow);
}

START_TEST(DeleteIpForwardEntry)
{
    MIB_IPFORWARDROW Best, Route = {0};
    DWORD Destination = inet_addr("198.51.100.239");
    DWORD Error = GetBestRoute(Destination, 0, &Best);

    if (Error != NO_ERROR || Best.dwForwardMask == INADDR_NONE || !Best.dwForwardNextHop)
    {
        skip("An indirect IPv4 route without an existing host route is required\n");
        return;
    }

    Route.dwForwardDest = Destination;
    Route.dwForwardMask = INADDR_NONE;
    Route.dwForwardIfIndex = Best.dwForwardIfIndex;
    Route.dwForwardNextHop = Best.dwForwardNextHop;
    Route.dwForwardProto = MIB_IPPROTO_NETMGMT;
    Route.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
    Route.dwForwardMetric1 = Best.dwForwardMetric1;

    Error = CreateIpForwardEntry(&Route);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Changing IPv4 routes requires elevation\n");
        return;
    }
    ok(Error == NO_ERROR, "Creating the test route returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;

    Error = DeleteIpForwardEntry(&Route);
    ok(Error == NO_ERROR, "Deleting the test route returned %lu\n", Error);
    if (Error == NO_ERROR)
    {
        Error = DeleteIpForwardEntry(&Route);
        ok(Error == ERROR_NOT_FOUND, "Deleting the absent route returned %lu\n", Error);
    }

    TestMaskedRoutes(&Best);
}
