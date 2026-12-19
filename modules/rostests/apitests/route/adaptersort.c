/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the route command adapter ordering helper
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winsock2.h>
#include <iphlpapi.h>

#include "adaptersort.h"

static void TestOrdering(void)
{
    IP_ADAPTER_ADDRESSES Loopback = { 0 };
    IP_ADAPTER_ADDRESSES Ethernet = { 0 };
    IP_ADAPTER_ADDRESSES Tunnel = { 0 };
    PIP_ADAPTER_ADDRESSES Slots[3];
    PIP_ADAPTER_ADDRESSES Left;
    PIP_ADAPTER_ADDRESSES Right;

    Loopback.IfIndex = 1;
    Tunnel.IfIndex = 2;
    Ethernet.IfIndex = 6;

    Left = &Loopback;
    Right = &Ethernet;
    ok(CompareAdapterAddressesForSort(&Left, &Right) > 0,
       "ifindex 1 compared against 6 in the wrong direction\n");
    ok(CompareAdapterAddressesForSort(&Right, &Left) < 0,
       "ifindex 6 compared against 1 in the wrong direction\n");
    ok(CompareAdapterAddressesForSort(&Left, &Left) == 0,
       "equal ifindexes did not compare equal\n");

    Slots[0] = &Loopback;
    Slots[1] = &Ethernet;
    Slots[2] = &Tunnel;
    qsort(Slots, 3, sizeof(Slots[0]), CompareAdapterAddressesForSort);

    ok(Slots[0] == &Ethernet && Slots[1] == &Tunnel && Slots[2] == &Loopback,
       "qsort order is %lu,%lu,%lu; expected descending 6,2,1\n",
       Slots[0]->IfIndex, Slots[1]->IfIndex, Slots[2]->IfIndex);
}

static void TestSlotBoundary(void)
{
    SYSTEM_INFO SystemInfo;
    BYTE *Pages;
    DWORD OldProtect;
    IP_ADAPTER_ADDRESSES Low = { 0 };
    IP_ADAPTER_ADDRESSES High = { 0 };
    PIP_ADAPTER_ADDRESSES HighSlot;
    PIP_ADAPTER_ADDRESSES *GuardedSlot;
    SIZE_T PageSize;

    if (sizeof(void *) != sizeof(ULONG))
    {
        skip("the strict slot-boundary placement is specific to 32-bit pointers\n");
        return;
    }

    GetSystemInfo(&SystemInfo);
    PageSize = SystemInfo.dwPageSize;
    Pages = VirtualAlloc(NULL, 2 * PageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!Pages)
    {
        skip("VirtualAlloc failed with %lu\n", GetLastError());
        return;
    }

    if (!VirtualProtect(Pages + PageSize, PageSize, PAGE_NOACCESS, &OldProtect))
    {
        skip("VirtualProtect failed with %lu\n", GetLastError());
        VirtualFree(Pages, 0, MEM_RELEASE);
        return;
    }

    Low.IfIndex = 2;
    High.IfIndex = 6;
    HighSlot = &High;

    /* The final slot read crosses into the guard page when slots are treated as objects. */
    GuardedSlot = (PIP_ADAPTER_ADDRESSES *)(Pages + PageSize - sizeof(*GuardedSlot));
    *GuardedSlot = &Low;

    ok(CompareAdapterAddressesForSort(GuardedSlot, &HighSlot) > 0,
       "guarded slot comparison returned the wrong direction\n");

    VirtualFree(Pages, 0, MEM_RELEASE);
}

START_TEST(adaptersort)
{
    TestOrdering();
    TestSlotBoundary();
}
