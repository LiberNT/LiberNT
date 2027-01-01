/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A failed contiguous allocation reclaims memory only where it may wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntio.c"
#include <hostrt.h>

UCHAR KeNumberNodes = 1;
static ULONG Tries, Balances, Reliefs;

BOOLEAN MiProtectionFromWin32(ULONG Protect, PULONG Protection)
{
    HOST_CHECK(Protect == (PAGE_READWRITE | PAGE_NOCACHE));
    *Protection = MI_PROT_READWRITE;
    return TRUE;
}

NTSTATUS MiAllocateContiguousMemory(PMI_SYSTEM System, ULONG64 Bytes, ULONG64 Low, ULONG64 High, ULONG64 Boundary,
                                    MI_CACHE_TYPE CacheType, ULONG Protection, PULONG64 Va)
{
    HOST_CHECK(Bytes == PAGE_SIZE && CacheType == MiCacheNone);
    *Va = 0;
    return ++Tries < 16 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_INVALID_PARAMETER;
}

ULONG MiBalanceMemory(PMI_SYSTEM System, PMI_PROCESS_MANAGER Manager)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    Balances++;
    return 1;
}

BOOLEAN MiRelieveFragmentation(PMI_SYSTEM System, PMI_PROCESS_MANAGER Manager, PULONG Pass)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    Reliefs++;
    return (*Pass)++ < 1;
}

int main(void)
{
    PHYSICAL_ADDRESS Zero = {0}, Highest = {0xFFFFFFFF};

    HOST_CHECK(!MmAllocateContiguousNodeMemory(PAGE_SIZE, Zero, Highest, Zero, PAGE_READWRITE | PAGE_NOCACHE, MM_ANY_NODE_OK));
    HOST_CHECK(Tries == 4 && Balances == 2 && Reliefs == 2);

    Tries = Balances = Reliefs = 0;
    KfRaiseIrql(DISPATCH_LEVEL);
    HOST_CHECK(!MmAllocateContiguousNodeMemory(PAGE_SIZE, Zero, Highest, Zero, PAGE_READWRITE | PAGE_NOCACHE, MM_ANY_NODE_OK));
    HOST_CHECK(Tries == 1 && Balances == 0 && Reliefs == 0);
    return HOST_CHECK_DONE();
}
