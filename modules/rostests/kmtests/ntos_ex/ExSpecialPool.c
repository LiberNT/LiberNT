/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Verify Special Pool mappings with SPECIALPOOL=SpKt
 */

#include <kmt_test.h>

#define SPECIAL_TAG 'tKpS'
#define TEST_SIZE (PAGE_SIZE / 2)

START_TEST(ExSpecialPool)
{
    PUCHAR Block;
    ULONG_PTR Address;
    ULONG_PTR Guard;
    BOOLEAN Quota = TRUE;
    KIRQL OldIrql;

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

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    RtlFillMemory(Block, TEST_SIZE, 0x57);
    ExFreePoolWithTag(Block, SPECIAL_TAG);
    KeLowerIrql(OldIrql);

    ok(!MmIsAddressValid((PVOID)Address),
       "Freed Special Pool address %p is still mapped\n", (PVOID)Address);
}
