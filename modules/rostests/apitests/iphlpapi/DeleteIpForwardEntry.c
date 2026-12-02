/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>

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
}
