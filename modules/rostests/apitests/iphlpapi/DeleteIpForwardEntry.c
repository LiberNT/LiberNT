/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DeleteIpForwardEntry on the exact IPv4 route row
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <netioapi.h>

static
BOOL
FindRoute(
    _In_ const MIB_IPFORWARDROW *Route,
    _Out_opt_ DWORD *Metric,
    _Out_opt_ MIB_IPFORWARDROW *DirectRow)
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
                    (DirectRow ? Row->dwForwardType == MIB_IPROUTE_TYPE_DIRECT :
                                 Row->dwForwardNextHop == Route->dwForwardNextHop);
            if (Found && DirectRow)
                *DirectRow = *Row;
            if (Found && Metric)
                *Metric = Row->dwForwardMetric1;
        }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Found;
}

/*
 * Calls SetIpForwardEntry2 with an unchanged (MAXDWORD) metric under a token
 * whose Administrators group is deny-only, and reports the status back.
 * Windows 11 reference: the unchanged-metric update is access-checked like
 * any other route mutation, so the restricted caller is denied.
 */
static
DWORD
SetUnchangedMetricAsRestrictedUser(
    _In_ const MIB_IPFORWARD_ROW2 *Row)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
    PSID AdminsSid = NULL;
    SID_AND_ATTRIBUTES DenyOnly = {0};
    HANDLE Token = NULL, Restricted = NULL;
    MIB_IPFORWARD_ROW2 Copy = *Row;
    DWORD Error = (DWORD)-1;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Token))
        return (DWORD)-1;
    if (!AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &AdminsSid))
    {
        CloseHandle(Token);
        return (DWORD)-1;
    }
    DenyOnly.Sid = AdminsSid;
    DenyOnly.Attributes = 0;
    if (!CreateRestrictedToken(Token, 0, 1, &DenyOnly, 0, NULL, 0, NULL, &Restricted))
    {
        FreeSid(AdminsSid);
        CloseHandle(Token);
        return (DWORD)-1;
    }
    Copy.Metric = MAXDWORD;
    if (ImpersonateLoggedOnUser(Restricted))
    {
        Error = SetIpForwardEntry2(&Copy);
        if (!RevertToSelf())
        {
            /* The thread is still running under the restricted token: every
               further route operation would execute under an uncertain
               identity, so the test process cannot continue meaningfully. */
            ok(0, "RevertToSelf failed, error %lu; stopping the test process\n",
               GetLastError());
            ExitProcess(1);
        }
    }
    CloseHandle(Restricted);
    FreeSid(AdminsSid);
    CloseHandle(Token);
    return Error;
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
    Error = CreateIpForwardEntry(&Wide);
    ok(Error == ERROR_OBJECT_ALREADY_EXISTS, "Creating the /24 route again returned %lu\n", Error);
    Error = CreateIpForwardEntry(&Narrow);
    ok(Error == NO_ERROR, "Creating the /25 route returned %lu\n", Error);
    if (Error != NO_ERROR)
    {
        DeleteIpForwardEntry(&Wide);
        return;
    }

    Error = DeleteIpForwardEntry(&Narrow);
    ok(Error == NO_ERROR, "Deleting the /25 route returned %lu\n", Error);
    ok(!FindRoute(&Narrow, NULL, NULL), "The /25 route is still present\n");
    ok(FindRoute(&Wide, NULL, NULL), "Deleting the /25 route removed the /24 route\n");

    Error = DeleteIpForwardEntry(&Wide);
    ok(Error == NO_ERROR, "Deleting the /24 route returned %lu\n", Error);
    ok(!FindRoute(&Wide, NULL, NULL), "The /24 route is still present\n");
    if (FindRoute(&Narrow, NULL, NULL))
        DeleteIpForwardEntry(&Narrow);
}

static VOID TestRouteMetrics(MIB_IPFORWARDROW Route)
{
    MIB_IPINTERFACE_ROW Iface = {0};
    MIB_IPFORWARD_ROW2 Row;
    DWORD Metric = 0;
    DWORD Error;

    Iface.Family = AF_INET;
    Iface.InterfaceIndex = Route.dwForwardIfIndex;
    Error = GetIpInterfaceEntry(&Iface);
    ok(Error == NO_ERROR, "Getting the interface metric returned %lu\n", Error);
    if (Error) return;

    Route.dwForwardMetric1 = Iface.Metric + 7;
    Error = SetIpForwardEntry(&Route);
    ok(Error == NO_ERROR, "Setting the combined metric returned %lu\n", Error);
    ok(FindRoute(&Route, &Metric, NULL) && Metric == Route.dwForwardMetric1,
       "Route metric is %lu, expected %lu\n", Metric, Route.dwForwardMetric1);

    if (Iface.Metric)
    {
        Route.dwForwardMetric1 = Iface.Metric - 1;
        Error = SetIpForwardEntry(&Route);
        ok(Error == ERROR_BAD_ARGUMENTS, "Setting a metric below the interface cost returned %lu\n", Error);
    }
    Route.dwForwardMetric1 = MAXDWORD;
    Error = SetIpForwardEntry(&Route);
    ok(Error == ERROR_INVALID_PARAMETER, "Setting MAXDWORD as the combined metric returned %lu\n", Error);

    InitializeIpForwardEntry(&Row);
    Row.InterfaceIndex = Route.dwForwardIfIndex;
    Row.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    Row.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Route.dwForwardDest;
    Row.DestinationPrefix.PrefixLength = 32;
    Row.NextHop.Ipv4.sin_family = AF_INET;
    Row.NextHop.Ipv4.sin_addr.s_addr = Route.dwForwardNextHop;
    Error = GetIpForwardEntry2(&Row);
    ok(Error == NO_ERROR && Row.Metric == 7, "Raw metric after legacy update is %lu, status %lu\n", Row.Metric, Error);
    if (Error) return;

    Row.Metric = 12;
    Error = SetIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "Setting a raw metric returned %lu\n", Error);
    Row.Metric = MAXDWORD;
    Error = SetIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "Leaving the metric unchanged returned %lu\n", Error);
    ok(FindRoute(&Route, &Metric, NULL) && Metric == Iface.Metric + 12,
       "Combined metric after modern updates is %lu, expected %lu\n", Metric, Iface.Metric + 12);

    /*
     * Windows 11 reference: the unchanged-metric update goes through the
     * writable provider like any other mutation, so a caller without
     * administrator privileges is denied even though nothing would change.
     */
    {
        DWORD RestrictedError = SetUnchangedMetricAsRestrictedUser(&Row);
        ok(RestrictedError == ERROR_ACCESS_DENIED,
           "unchanged-metric update without administrator privileges returned %lu, expected %lu\n",
           RestrictedError, (DWORD)ERROR_ACCESS_DENIED);
    }
}

static VOID TestDirectMetric(DWORD IfIndex)
{
    MIB_IPFORWARD_ROW2 Row;
    MIB_IPFORWARDROW Key = {0}, Legacy;
    DWORD Error;

    InitializeIpForwardEntry(&Row);
    Row.InterfaceIndex = IfIndex;
    Row.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    Row.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = inet_addr("198.51.100.238");
    Row.DestinationPrefix.PrefixLength = 32;
    Row.NextHop.Ipv4.sin_family = AF_INET;
    Row.Metric = 13;
    Error = CreateIpForwardEntry2(&Row);
    if (Error == ERROR_OBJECT_ALREADY_EXISTS)
    {
        skip("The direct host route already exists\n");
        return;
    }
    ok(Error == NO_ERROR, "Creating the direct host route returned %lu\n", Error);
    if (Error) return;

    Key.dwForwardDest = Row.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr;
    Key.dwForwardMask = INADDR_NONE;
    Key.dwForwardIfIndex = IfIndex;
    if (FindRoute(&Key, NULL, &Legacy))
    {
        Legacy.dwForwardMetric1 += 6;
        Error = SetIpForwardEntry(&Legacy);
        ok(Error == NO_ERROR, "Updating the enumerated direct route returned %lu\n", Error);
        Error = GetIpForwardEntry2(&Row);
        ok(Error == NO_ERROR && Row.Metric == 19, "Direct route metric is %lu, status %lu\n", Row.Metric, Error);
    }
    else
        ok(FALSE, "Direct host route missing from the legacy table\n");
    Error = DeleteIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "Deleting the direct host route returned %lu\n", Error);
}

static VOID TestCreateMetric(const MIB_IPFORWARDROW *Best)
{
    MIB_IPINTERFACE_ROW Iface = {0};
    MIB_IPFORWARDROW Route = {0};
    MIB_IPFORWARD_ROW2 Row;
    DWORD Metric = 0;
    DWORD Error;
    ULONG Offset;

    Iface.Family = AF_INET;
    Iface.InterfaceIndex = Best->dwForwardIfIndex;
    Error = GetIpInterfaceEntry(&Iface);
    ok(Error == NO_ERROR, "Getting the interface metric returned %lu\n", Error);
    if (Error) return;

    Route.dwForwardDest = inet_addr("198.51.100.237");
    Route.dwForwardMask = INADDR_NONE;
    Route.dwForwardIfIndex = Best->dwForwardIfIndex;
    Route.dwForwardNextHop = Best->dwForwardNextHop;
    Route.dwForwardProto = MIB_IPPROTO_NETMGMT;
    Route.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
    InitializeIpForwardEntry(&Row);
    Row.InterfaceIndex = Route.dwForwardIfIndex;
    Row.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    Row.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Route.dwForwardDest;
    Row.DestinationPrefix.PrefixLength = 32;
    Row.NextHop.Ipv4.sin_family = AF_INET;
    Row.NextHop.Ipv4.sin_addr.s_addr = Route.dwForwardNextHop;

    for (Offset = 0; Offset <= 3; Offset += 3)
    {
        Route.dwForwardMetric1 = Iface.Metric + Offset;
        Error = CreateIpForwardEntry(&Route);
        ok(Error == NO_ERROR, "Creating a route %lu above the interface cost returned %lu\n", Offset, Error);
        if (Error) return;

        ok(FindRoute(&Route, &Metric, NULL) && Metric == Iface.Metric + Offset,
           "Created route metric is %lu, expected %lu\n", Metric, Iface.Metric + Offset);
        Row.Metric = MAXDWORD;
        Error = GetIpForwardEntry2(&Row);
        ok(Error == NO_ERROR && Row.Metric == Offset, "Raw metric of the created route is %lu, expected %lu, status %lu\n",
           Row.Metric, Offset, Error);
        Error = DeleteIpForwardEntry(&Route);
        ok(Error == NO_ERROR, "Deleting the created route returned %lu\n", Error);

        Row.Metric = Offset;
        Error = CreateIpForwardEntry2(&Row);
        ok(Error == NO_ERROR, "Creating a route with the raw metric %lu returned %lu\n", Offset, Error);
        if (Error) return;
        Row.Metric = MAXDWORD;
        Error = GetIpForwardEntry2(&Row);
        ok(Error == NO_ERROR && Row.Metric == Offset, "Raw metric is %lu, expected %lu, status %lu\n", Row.Metric, Offset,
           Error);
        ok(FindRoute(&Route, &Metric, NULL) && Metric == Iface.Metric + Offset,
           "Combined metric is %lu, expected %lu\n", Metric, Iface.Metric + Offset);
        Error = DeleteIpForwardEntry2(&Row);
        ok(Error == NO_ERROR, "Deleting the raw metric route returned %lu\n", Error);
    }

    if (Iface.Metric)
    {
        Route.dwForwardMetric1 = Iface.Metric - 1;
        Error = CreateIpForwardEntry(&Route);
        ok(Error == ERROR_BAD_ARGUMENTS, "Creating a route below the interface cost returned %lu\n", Error);
        if (Error == NO_ERROR)
        {
            ok(FindRoute(&Route, &Metric, NULL), "The route below the interface cost is missing\n");
            trace("The route below the interface cost has metric %lu, interface %lu\n", Metric, Iface.Metric);
            DeleteIpForwardEntry(&Route);
        }
    }

    Route.dwForwardIfIndex = 0x7FFFFFF0;
    Route.dwForwardMetric1 = Iface.Metric + 3;
    Error = CreateIpForwardEntry(&Route);
    ok(Error == ERROR_FILE_NOT_FOUND, "Creating a route on an unknown interface returned %lu\n", Error);
    if (Error == NO_ERROR)
        DeleteIpForwardEntry(&Route);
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

    ok(FindRoute(&Route, NULL, NULL), "Cannot find the new host route\n");
    TestRouteMetrics(Route);

    Error = DeleteIpForwardEntry(&Route);
    ok(Error == NO_ERROR, "Deleting the test route returned %lu\n", Error);
    if (Error == NO_ERROR)
    {
        Error = SetIpForwardEntry(&Route);
        ok(Error == ERROR_NOT_FOUND, "Setting the absent route returned %lu\n", Error);
        Error = DeleteIpForwardEntry(&Route);
        ok(Error == ERROR_NOT_FOUND, "Deleting the absent route returned %lu\n", Error);
    }

    TestMaskedRoutes(&Best);
    TestDirectMetric(Best.dwForwardIfIndex);
    TestCreateMetric(&Best);
}
