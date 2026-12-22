/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the route metric that route.exe and the DHCP client set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdio.h>

static
VOID
InitRow(
    _Out_ PMIB_IPFORWARD_ROW2 Row,
    _In_ const MIB_IPFORWARDROW *Best,
    _In_ DWORD Destination,
    _In_ UCHAR PrefixLength)
{
    InitializeIpForwardEntry(Row);
    Row->InterfaceIndex = Best->dwForwardIfIndex;
    Row->DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    Row->DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Destination;
    Row->DestinationPrefix.PrefixLength = PrefixLength;
    Row->NextHop.Ipv4.sin_family = AF_INET;
    Row->NextHop.Ipv4.sin_addr.s_addr = Best->dwForwardNextHop;
}

static
VOID
TestRouteExe(
    _In_ const MIB_IPFORWARDROW *Best)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Command[MAX_PATH + 128];
    const UCHAR *Hop = (const UCHAR *)&Best->dwForwardNextHop;
    MIB_IPFORWARD_ROW2 Row;
    DWORD Error, Wait, ExitCode = MAXDWORD;
    BOOL Ret;

    InitRow(&Row, Best, inet_addr("198.51.100.236"), 32);
    if (GetIpForwardEntry2(&Row) == NO_ERROR)
    {
        skip("The test route already exists\n");
        return;
    }

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(Command, ARRAYSIZE(Command),
               L"\"%ls\\route.exe\" add 198.51.100.236 mask 255.255.255.255 %u.%u.%u.%u metric 5 if %lu", System,
               Hop[0], Hop[1], Hop[2], Hop[3], Best->dwForwardIfIndex);
    Command[ARRAYSIZE(Command) - 1] = UNICODE_NULL;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "Could not start route.exe, error %lu\n", GetLastError());
    if (!Ret)
        return;
    Wait = WaitForSingleObject(Process.hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "route.exe did not end, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "route.exe returned %lu\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    Error = GetIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "The route of route.exe is missing, error %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    ok(Row.Metric == 5, "route.exe set the raw metric %lu\n", Row.Metric);
    Error = DeleteIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "Deleting the route returned %lu\n", Error);
}

static
VOID
TestDhcpRoute(
    _In_ const MIB_IPFORWARDROW *Best)
{
    PIP_ADAPTER_INFO Adapters, Adapter;
    MIB_IPFORWARD_ROW2 Row;
    ULONG Size = 0;
    DWORD Error;
    BOOL Dhcp = FALSE;

    Error = GetAdaptersInfo(NULL, &Size);
    ok(Error == ERROR_BUFFER_OVERFLOW, "GetAdaptersInfo returned %lu\n", Error);
    Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Adapters)
        return;
    Error = GetAdaptersInfo(Adapters, &Size);
    ok(Error == NO_ERROR, "GetAdaptersInfo returned %lu\n", Error);
    for (Adapter = Error == NO_ERROR ? Adapters : NULL; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->Index == Best->dwForwardIfIndex)
            Dhcp = Adapter->DhcpEnabled;
    }
    HeapFree(GetProcessHeap(), 0, Adapters);
    if (!Dhcp)
    {
        skip("The adapter of the default route does not use DHCP\n");
        return;
    }

    InitRow(&Row, Best, 0, 0);
    Error = GetIpForwardEntry2(&Row);
    ok(Error == NO_ERROR, "The default route is missing, error %lu\n", Error);
    if (Error == NO_ERROR)
        ok(Row.Metric == 0, "The DHCP client set the raw metric %lu\n", Row.Metric);
}

START_TEST(RouteMetricCallers)
{
    MIB_IPFORWARDROW Best;
    DWORD Error;

    Error = GetBestRoute(inet_addr("198.51.100.236"), 0, &Best);
    if (Error != NO_ERROR || Best.dwForwardDest != 0 || Best.dwForwardNextHop == 0)
    {
        skip("No default route, error %lu\n", Error);
        return;
    }
    TestRouteExe(&Best);
    TestDhcpRoute(&Best);
}
