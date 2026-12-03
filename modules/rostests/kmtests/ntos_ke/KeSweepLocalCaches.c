/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     KeSweepLocalCaches behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef VOID (NTAPI *PSWEEP)(VOID);

START_TEST(KeSweepLocalCaches)
{
    UNICODE_STRING Name;
    PSWEEP pSweep;
    volatile ULONG64 *Data;
    KIRQL OldIrql;
    ULONG i;

    RtlInitUnicodeString(&Name, L"KeSweepLocalCaches");
    pSweep = MmGetSystemRoutineAddress(&Name);
    if (!pSweep)
    {
        skip(FALSE, "KeSweepLocalCaches missing\n");
        return;
    }

    Data = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, 'wSeK');
    if (!skip(Data != NULL, "no memory\n"))
    {
        for (i = 0; i < PAGE_SIZE / sizeof(ULONG64); i++)
            Data[i] = 0x0123456789ABCDEFULL ^ i;
        pSweep();
        for (i = 0; i < PAGE_SIZE / sizeof(ULONG64); i++)
            if (Data[i] != (0x0123456789ABCDEFULL ^ i))
                break;
        ok_eq_ulong(i, (ULONG)(PAGE_SIZE / sizeof(ULONG64)));
        ok_irql(PASSIVE_LEVEL);

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        for (i = 0; i < PAGE_SIZE / sizeof(ULONG64); i++)
            Data[i] = ~(0x0123456789ABCDEFULL ^ i);
        pSweep();
        for (i = 0; i < PAGE_SIZE / sizeof(ULONG64); i++)
            if (Data[i] != ~(0x0123456789ABCDEFULL ^ i))
                break;
        ok_irql(DISPATCH_LEVEL);
        KeLowerIrql(OldIrql);
        ok_eq_ulong(i, (ULONG)(PAGE_SIZE / sizeof(ULONG64)));
        ExFreePoolWithTag((PVOID)Data, 'wSeK');
    }
}
