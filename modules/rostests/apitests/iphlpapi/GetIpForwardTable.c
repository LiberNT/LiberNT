/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 route enumeration across an Ethernet link down/up cycle
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <stdlib.h>

#define LINK_POLL_MS 500
#define LINK_DOWN_DEADLINE_MS 150000
#define LINK_UP_DEADLINE_MS 150000

static
DWORD
ReadOperStatus(
    _In_ DWORD Index)
{
    MIB_IFROW Row;

    ZeroMemory(&Row, sizeof(Row));
    Row.dwIndex = Index;
    if (GetIfEntry(&Row) != NO_ERROR)
        return MIB_IF_OPER_STATUS_NON_OPERATIONAL;
    return Row.dwOperStatus;
}

static
BOOL
IsLinkDown(
    _In_ DWORD Status)
{
    return Status == MIB_IF_OPER_STATUS_DISCONNECTED ||
           Status == MIB_IF_OPER_STATUS_NON_OPERATIONAL;
}

/*
 * Selects the lifecycle interfaces.  Explicit indices win; otherwise the
 * qemu user-network layout is auto-detected: the first user-net NIC is
 * 10.0.2.0/24 (the one the harness toggles) and the second is 10.0.3.0/24.
 */
static
BOOL
InterfaceHasAddressIn(
    _In_ DWORD Index,
    _In_ DWORD Network,
    _In_ DWORD Mask)
{
    PMIB_IPADDRTABLE Table;
    DWORD Error, Size = 0, i;
    BOOL Found = FALSE;

    Error = GetIpAddrTable(NULL, &Size, FALSE);
    if (Error != ERROR_INSUFFICIENT_BUFFER || !Size)
        return FALSE;
    Table = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Table)
        return FALSE;
    Error = GetIpAddrTable(Table, &Size, FALSE);
    if (Error == NO_ERROR)
    {
        for (i = 0; i < Table->dwNumEntries; ++i)
            if (Table->table[i].dwIndex == Index &&
                (Table->table[i].dwAddr & Mask) == Network)
            {
                Found = TRUE;
                break;
            }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Found;
}

static
BOOL
SelectInterfaces(
    _Out_ PDWORD LinkIndex,
    _Out_ PDWORD OtherIndex)
{
    WCHAR Index[16];
    PMIB_IFTABLE IfTable;
    DWORD Error, Size = 0, i;

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_LINK_IFINDEX", Index, ARRAYSIZE(Index)) &&
        (*LinkIndex = wcstoul(Index, NULL, 10)) &&
        GetEnvironmentVariableW(L"LIBERNT_TEST_OTHER_IFINDEX", Index, ARRAYSIZE(Index)) &&
        (*OtherIndex = wcstoul(Index, NULL, 10)))
    {
        return TRUE;
    }

    *LinkIndex = 0;
    *OtherIndex = 0;
    Error = GetIfTable(NULL, &Size, FALSE);
    if (Error != ERROR_INSUFFICIENT_BUFFER || !Size)
        return FALSE;
    IfTable = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!IfTable)
        return FALSE;
    Error = GetIfTable(IfTable, &Size, FALSE);
    if (Error == NO_ERROR)
    {
        for (i = 0; i < IfTable->dwNumEntries; ++i)
        {
            DWORD IfIndex = IfTable->table[i].dwIndex;

            if (!*LinkIndex && InterfaceHasAddressIn(IfIndex, 0x0002000A, 0x00FFFFFF))
                *LinkIndex = IfIndex;   /* 10.0.2.0/24 in network byte order */
            if (!*OtherIndex && InterfaceHasAddressIn(IfIndex, 0x0003000A, 0x00FFFFFF))
                *OtherIndex = IfIndex;  /* 10.0.3.0/24 in network byte order */
        }
    }
    HeapFree(GetProcessHeap(), 0, IfTable);
    return *LinkIndex && *OtherIndex;
}

static
DWORD
CountRoutesFor(
    _In_ DWORD Index,
    _Out_ PDWORD TotalRoutes)
{
    PMIB_IPFORWARDTABLE Table;
    DWORD Error, Size = 0, Count = 0, i;

    *TotalRoutes = 0;
    Error = GetIpForwardTable(NULL, &Size, FALSE);
    if (Error != ERROR_INSUFFICIENT_BUFFER || !Size)
        return (DWORD)-1;
    Table = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Table)
        return (DWORD)-1;
    Error = GetIpForwardTable(Table, &Size, FALSE);
    if (Error == NO_ERROR)
    {
        *TotalRoutes = Table->dwNumEntries;
        for (i = 0; i < Table->dwNumEntries; ++i)
            if (Table->table[i].dwForwardIfIndex == Index)
                ++Count;
    }
    else
    {
        Count = (DWORD)-1;
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Count;
}

START_TEST(GetIpForwardTable)
{
    DWORD LinkIndex, OtherIndex, Status, Total, LinkRoutes, OtherRoutes;
    DWORD Waited;
    BOOL SawDown = FALSE, DownLinkChecked = FALSE, DownOtherChecked = FALSE;

    /* DHCP may still be configuring when the test starts: retry selection */
    for (Waited = 0; Waited < 90000; Waited += LINK_POLL_MS)
    {
        if (SelectInterfaces(&LinkIndex, &OtherIndex))
            break;
        Sleep(LINK_POLL_MS);
    }
    if (!SelectInterfaces(&LinkIndex, &OtherIndex))
    {
        skip("Set LIBERNT_TEST_LINK_IFINDEX and LIBERNT_TEST_OTHER_IFINDEX, or run in the two-NIC qemu layout (10.0.2.x toggled, 10.0.3.x control)\n");
        return;
    }
    ok(LinkIndex != OtherIndex, "link and control interfaces must differ (%lu)\n", LinkIndex);

    /*
     * Phase 1, baseline before the disconnect: both interfaces carry routes.
     * Everything is state-driven with bounded waits: the boot may still be
     * configuring DHCP when the test starts, and the harness may already have
     * dropped the link once, so first wait for the link to be up, then for
     * the routes to appear.
     */
    for (Waited = 0; Waited < LINK_UP_DEADLINE_MS; Waited += LINK_POLL_MS)
    {
        Status = ReadOperStatus(LinkIndex);
        if (!IsLinkDown(Status))
            break;
        Sleep(LINK_POLL_MS);
    }
    ok(!IsLinkDown(Status), "link interface %lu never came up for the baseline within %lu ms\n",
       LinkIndex, (DWORD)LINK_UP_DEADLINE_MS);
    if (IsLinkDown(Status))
    {
        skip("link interface %lu stays down, the lifecycle cannot be driven\n", LinkIndex);
        return;
    }
    for (Waited = 0; Waited < 90000; Waited += LINK_POLL_MS)
    {
        LinkRoutes = CountRoutesFor(LinkIndex, &Total);
        OtherRoutes = CountRoutesFor(OtherIndex, &Total);
        if (LinkRoutes != (DWORD)-1 && OtherRoutes != (DWORD)-1 && LinkRoutes >= 1 && OtherRoutes >= 1)
            break;
        Sleep(LINK_POLL_MS);
    }
    ok(LinkRoutes != (DWORD)-1, "baseline route enumeration failed\n");
    ok(LinkRoutes >= 1, "baseline: link interface %lu has %lu routes before disconnect\n", LinkIndex, LinkRoutes);
    ok(OtherRoutes != (DWORD)-1, "baseline route enumeration for the second interface failed\n");
    ok(OtherRoutes >= 1, "baseline: second interface %lu has %lu routes before disconnect\n", OtherIndex, OtherRoutes);
    if (!LinkRoutes || !OtherRoutes)
    {
        skip("baseline routes are missing, the lifecycle result would not mean anything\n");
        return;
    }

    /*
     * Phase 2: wait for the link to go down (the harness drops it, or a cable
     * is unplugged), then verify enumeration while it is down.
     */
    for (Waited = 0; Waited < LINK_DOWN_DEADLINE_MS; Waited += LINK_POLL_MS)
    {
        Status = ReadOperStatus(LinkIndex);
        if (IsLinkDown(Status))
        {
            SawDown = TRUE;
            break;
        }
        Sleep(LINK_POLL_MS);
    }
    ok(SawDown, "link interface %lu never went down within %lu ms\n", LinkIndex, (DWORD)LINK_DOWN_DEADLINE_MS);
    if (SawDown)
    {
        /* sample route visibility immediately, inside the down window */
        LinkRoutes = CountRoutesFor(LinkIndex, &Total);
        ok(LinkRoutes == 0, "down: link interface %lu still exposes %lu routes\n", LinkIndex, LinkRoutes);
        DownLinkChecked = TRUE;
        OtherRoutes = CountRoutesFor(OtherIndex, &Total);
        /* (DWORD)-1 is the enumeration-failure sentinel and numerically passes a >= 1 test */
        ok(OtherRoutes != (DWORD)-1, "down: route enumeration for the second interface failed\n");
        ok(OtherRoutes != (DWORD)-1 && OtherRoutes >= 1,
           "down: second interface %lu lost visibility with %lu routes while the first is down\n",
           OtherIndex, OtherRoutes);
        DownOtherChecked = TRUE;

        /* Phase 3: wait for the link to return, then verify enumeration resumes. */
        for (Waited = 0; Waited < LINK_UP_DEADLINE_MS; Waited += LINK_POLL_MS)
        {
            Status = ReadOperStatus(LinkIndex);
            if (!IsLinkDown(Status))
                break;
            Sleep(LINK_POLL_MS);
        }
        ok(!IsLinkDown(Status), "link interface %lu never came back within %lu ms\n", LinkIndex, (DWORD)LINK_UP_DEADLINE_MS);
        if (!IsLinkDown(Status))
        {
            /* DHCP can need a moment before the routes are re-created */
            for (Waited = 0; Waited < 30000; Waited += LINK_POLL_MS)
            {
                LinkRoutes = CountRoutesFor(LinkIndex, &Total);
                if (LinkRoutes != (DWORD)-1 && LinkRoutes >= 1)
                    break;
                Sleep(LINK_POLL_MS);
            }
            ok(LinkRoutes != (DWORD)-1, "restored: route enumeration for the link interface failed\n");
            ok(LinkRoutes != (DWORD)-1 && LinkRoutes >= 1,
               "restored: link interface %lu has %lu routes after reconnect\n", LinkIndex, LinkRoutes);
            OtherRoutes = CountRoutesFor(OtherIndex, &Total);
            ok(OtherRoutes != (DWORD)-1, "restored: route enumeration for the second interface failed\n");
            ok(OtherRoutes != (DWORD)-1 && OtherRoutes >= 1,
               "restored: second interface %lu has %lu routes after reconnect\n", OtherIndex, OtherRoutes);
        }
    }

    ok(DownLinkChecked, "down-state route suppression was never checked\n");
    ok(DownOtherChecked, "down-state second-interface visibility was never checked\n");
}
