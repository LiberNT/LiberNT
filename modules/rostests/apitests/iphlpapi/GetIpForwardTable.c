/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 route enumeration across an Ethernet link down/up cycle
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <stdlib.h>
#include <stdio.h>

#define LINK_POLL_MS 500
#define LINK_DOWN_DEADLINE_MS 150000
#define LINK_UP_DEADLINE_MS 150000

static
BOOL
WaitForLink(
    _In_ DWORD Index,
    _In_ BOOL WantDown)
{
    DWORD Waited, Error;
    DWORD Deadline = WantDown ? LINK_DOWN_DEADLINE_MS : LINK_UP_DEADLINE_MS;
    MIB_IFROW Row;

    for (Waited = 0; Waited < Deadline; Waited += LINK_POLL_MS)
    {
        ZeroMemory(&Row, sizeof(Row));
        Row.dwIndex = Index;
        Error = GetIfEntry(&Row);
        if (Error != NO_ERROR)
        {
            ok(FALSE, "GetIfEntry(%lu) failed with %lu\\n", Index, Error);
            return FALSE;
        }
        if (WantDown)
        {
            if (Row.dwOperStatus == MIB_IF_OPER_STATUS_DISCONNECTED ||
                Row.dwOperStatus == MIB_IF_OPER_STATUS_NON_OPERATIONAL)
                return TRUE;
        }
        else if (Row.dwOperStatus == MIB_IF_OPER_STATUS_OPERATIONAL ||
                 Row.dwOperStatus == MIB_IF_OPER_STATUS_CONNECTED)
        {
            return TRUE;
        }
        Sleep(LINK_POLL_MS);
    }
    ok(FALSE, "interface %lu never went %s within %lu ms\\n",
       Index, WantDown ? "down" : "up", Deadline);
    return FALSE;
}

static
VOID
AcknowledgePhase(const char *Phase)
{
    printf("GetIpForwardTable phase %s complete\\n", Phase);
    fflush(stdout);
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
    DWORD LinkIndex, OtherIndex, Total, LinkRoutes, OtherRoutes, Waited;

    for (Waited = 0; Waited < 90000; Waited += LINK_POLL_MS)
    {
        if (SelectInterfaces(&LinkIndex, &OtherIndex))
            break;
        Sleep(LINK_POLL_MS);
    }
    if (Waited >= 90000)
    {
        skip("Set LIBERNT_TEST_LINK_IFINDEX and LIBERNT_TEST_OTHER_IFINDEX or use the two-NIC QEMU fixture\\n");
        return;
    }
    ok(LinkIndex != OtherIndex, "link and control interfaces must differ (%lu)\\n", LinkIndex);
    if (LinkIndex == OtherIndex || !WaitForLink(LinkIndex, FALSE))
        return;

    /* Wait for DHCP before allowing the fixture to disconnect the adapter. */
    for (Waited = 0; Waited < 90000; Waited += LINK_POLL_MS)
    {
        LinkRoutes = CountRoutesFor(LinkIndex, &Total);
        OtherRoutes = CountRoutesFor(OtherIndex, &Total);
        if (LinkRoutes != (DWORD)-1 && OtherRoutes != (DWORD)-1 && LinkRoutes && OtherRoutes)
            break;
        Sleep(LINK_POLL_MS);
    }
    ok(LinkRoutes != (DWORD)-1, "baseline route enumeration failed\\n");
    ok(OtherRoutes != (DWORD)-1, "baseline control route enumeration failed\\n");
    if (LinkRoutes == (DWORD)-1 || OtherRoutes == (DWORD)-1)
        return;
    ok(LinkRoutes > 0, "baseline interface %lu has no routes\\n", LinkIndex);
    ok(OtherRoutes > 0, "baseline control %lu has no routes\\n", OtherIndex);
    if (!LinkRoutes || !OtherRoutes)
        return;
    AcknowledgePhase("baseline");

    if (!WaitForLink(LinkIndex, TRUE))
        return;
    LinkRoutes = CountRoutesFor(LinkIndex, &Total);
    OtherRoutes = CountRoutesFor(OtherIndex, &Total);
    ok(LinkRoutes == 0, "down interface %lu returned route count %lu\\n", LinkIndex, LinkRoutes);
    ok(OtherRoutes != (DWORD)-1 && OtherRoutes > 0,
       "down control %lu returned route count %lu\\n", OtherIndex, OtherRoutes);
    AcknowledgePhase("down");

    if (!WaitForLink(LinkIndex, FALSE))
        return;
    for (Waited = 0; Waited < 30000; Waited += LINK_POLL_MS)
    {
        LinkRoutes = CountRoutesFor(LinkIndex, &Total);
        if (LinkRoutes != (DWORD)-1 && LinkRoutes > 0)
            break;
        Sleep(LINK_POLL_MS);
    }
    OtherRoutes = CountRoutesFor(OtherIndex, &Total);
    ok(LinkRoutes != (DWORD)-1 && LinkRoutes > 0,
       "restored interface %lu returned route count %lu\\n", LinkIndex, LinkRoutes);
    ok(OtherRoutes != (DWORD)-1 && OtherRoutes > 0,
       "restored control %lu returned route count %lu\\n", OtherIndex, OtherRoutes);
    AcknowledgePhase("restored");
}
