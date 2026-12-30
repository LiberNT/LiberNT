/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     HalFlushIoBuffers export
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef VOID (NTAPI *PFLUSH)(PMDL, BOOLEAN, BOOLEAN);

START_TEST(HalFlushIoBuffers)
{
    UNICODE_STRING Name;
    PFLUSH pHal, pKe;
    PUCHAR Buffer;
    PMDL Mdl;
    ULONG i;

    RtlInitUnicodeString(&Name, L"HalFlushIoBuffers");
    pHal = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"KeFlushIoBuffers");
    pKe = MmGetSystemRoutineAddress(&Name);
    if (!pHal || !pKe)
    {
        skip(FALSE, "HalFlushIoBuffers missing\n");
        return;
    }
    ok_eq_pointer((PVOID)pHal, (PVOID)pKe);

    Buffer = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, 'lFaH');
    if (skip(Buffer != NULL, "no memory\n"))
        return;
    Mdl = IoAllocateMdl(Buffer, PAGE_SIZE, FALSE, FALSE, NULL);
    if (!skip(Mdl != NULL, "no MDL\n"))
    {
        MmBuildMdlForNonPagedPool(Mdl);
        for (i = 0; i < PAGE_SIZE; i++)
            Buffer[i] = (UCHAR)(i * 7);
        pHal(Mdl, FALSE, TRUE);
        pHal(Mdl, TRUE, TRUE);
        for (i = 0; i < PAGE_SIZE; i++)
            if (Buffer[i] != (UCHAR)(i * 7))
                break;
        ok_eq_ulong(i, (ULONG)PAGE_SIZE);
        IoFreeMdl(Mdl);
    }
    ExFreePoolWithTag(Buffer, 'lFaH');
}
