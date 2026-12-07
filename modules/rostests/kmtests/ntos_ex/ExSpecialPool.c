/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Special Pool mappings with SPECIALPOOL=SpKt
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <kmt_test.h>

#define SPECIAL_TAG 'tKpS'
#define TEST_SIZE (PAGE_SIZE / 2)

typedef struct
{
    ULONG_PTR Address;
    volatile LONG Before;
    volatile LONG After;
} SPECIAL_POOL_PROBE;

static ULONG_PTR NTAPI
ProbeLiveMapping(ULONG_PTR Parameter)
{
    SPECIAL_POOL_PROBE *Probe = (SPECIAL_POOL_PROBE *)Parameter;

    if (*(volatile UCHAR *)Probe->Address == 0x57)
        InterlockedIncrement(&Probe->Before);
    return 0;
}

static ULONG_PTR NTAPI
ProbeRetiredMapping(ULONG_PTR Parameter)
{
    SPECIAL_POOL_PROBE *Probe = (SPECIAL_POOL_PROBE *)Parameter;

    if (!MmIsAddressValid((PVOID)Probe->Address))
        InterlockedIncrement(&Probe->After);
    return 0;
}

START_TEST(ExSpecialPool)
{
    PUCHAR Block;
    ULONG_PTR Address;
    ULONG_PTR Guard;
    BOOLEAN Quota = TRUE;
    KIRQL OldIrql;
    SPECIAL_POOL_PROBE Probe = { 0 };
    ULONG Processors;

    Block = ExAllocatePoolWithTag(NonPagedPoolNx, TEST_SIZE, SPECIAL_TAG);
    ok(Block != NULL, "Special Pool allocation failed\n");
    if (Block == NULL)
        return;

    Address = (ULONG_PTR)Block;
    Guard = Address + TEST_SIZE;
    ok((Guard & (PAGE_SIZE - 1)) == 0,
       "Expected end alignment with SPECIALPOOL=SpKt, got %p\n", Block);

    if ((Guard & (PAGE_SIZE - 1)) != 0)
    {
        ExFreePoolWithTag(Block, SPECIAL_TAG);
        return;
    }

    ok(!MmIsAddressValid((PVOID)Guard), "Guard page %p is mapped\n", (PVOID)Guard);
    ok(ExQueryPoolBlockSize(Block, &Quota) == TEST_SIZE && !Quota,
       "Wrong size or quota for guarded allocation\n");

    RtlFillMemory(Block, TEST_SIZE, 0x57);
    Probe.Address = Address;
    Processors = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    KeIpiGenericCall(ProbeLiveMapping, (ULONG_PTR)&Probe);
    ok(Probe.Before == (LONG)Processors,
       "Live mapping read on %ld of %lu CPUs\n", Probe.Before, Processors);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    ExFreePoolWithTag(Block, SPECIAL_TAG);
    KeLowerIrql(OldIrql);

    KeIpiGenericCall(ProbeRetiredMapping, (ULONG_PTR)&Probe);
    ok(Probe.After == (LONG)Processors,
       "Retired mapping absent on %ld of %lu CPUs\n", Probe.After, Processors);
}
