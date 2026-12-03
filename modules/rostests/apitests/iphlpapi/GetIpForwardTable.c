/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 route enumeration after an Ethernet link goes down
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <stdlib.h>

START_TEST(GetIpForwardTable)
{
    MIB_IFROW Adapter = {0};
    PMIB_IPFORWARDTABLE Table;
    BOOL Found = FALSE;
    DWORD Error, i, Size = 0, Length;
    WCHAR Index[16];

    Length = GetEnvironmentVariableW(L"LIBERNT_TEST_DISCONNECTED_IFINDEX", Index, ARRAYSIZE(Index));
    if (!Length || Length >= ARRAYSIZE(Index))
    {
        skip("Set LIBERNT_TEST_DISCONNECTED_IFINDEX to the disconnected Ethernet interface index\n");
        return;
    }
    Adapter.dwIndex = wcstoul(Index, NULL, 10);
    Error = GetIfEntry(&Adapter);
    ok(Error == NO_ERROR, "Reading interface %lu returned %lu\n", Adapter.dwIndex, Error);
    if (Error) return;
    ok(Adapter.dwOperStatus == MIB_IF_OPER_STATUS_DISCONNECTED ||
       Adapter.dwOperStatus == MIB_IF_OPER_STATUS_NON_OPERATIONAL,
       "Interface %lu has operational status %lu\n", Adapter.dwIndex, (DWORD)Adapter.dwOperStatus);

    Error = GetIpForwardTable(NULL, &Size, FALSE);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "Querying route table size returned %lu\n", Error);
    if (Error != ERROR_INSUFFICIENT_BUFFER) return;
    Table = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Table) return;
    Error = GetIpForwardTable(Table, &Size, FALSE);
    ok(Error == NO_ERROR, "Enumerating routes returned %lu\n", Error);
    if (!Error)
    {
        for (i = 0; i < Table->dwNumEntries; ++i)
            if (Table->table[i].dwForwardIfIndex == Adapter.dwIndex) Found = TRUE;
        ok(!Found, "Found a route on disconnected DHCP interface %lu\n", Adapter.dwIndex);
    }
    HeapFree(GetProcessHeap(), 0, Table);
}
