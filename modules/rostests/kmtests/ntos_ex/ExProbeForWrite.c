/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check the writable user buffer probe across page boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <kmt_test.h>

START_TEST(ExProbeForWrite)
{
    PVOID Base = NULL, Middle;
    SIZE_T Size = 3 * PAGE_SIZE;
    ULONG OldProtection;
    NTSTATUS Status;
    PUCHAR Bytes;

    KmtStartSeh();
        ProbeForWrite(NULL, 0, sizeof(ULONG));
    KmtEndSeh(STATUS_SUCCESS);
    KmtStartSeh();
        ProbeForWrite(NULL, sizeof(ULONG), sizeof(ULONG));
    KmtEndSeh(STATUS_ACCESS_VIOLATION);

    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                     MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Bytes = Base;
    Bytes[PAGE_SIZE - 1] = 1;
    Bytes[PAGE_SIZE] = 2;
    Bytes[2 * PAGE_SIZE] = 3;
    KmtStartSeh();
        ProbeForWrite(Bytes + PAGE_SIZE - 1, PAGE_SIZE + 2, 1);
    KmtEndSeh(STATUS_SUCCESS);
    ok_eq_int(Bytes[PAGE_SIZE - 1], 1);
    ok_eq_int(Bytes[PAGE_SIZE], 2);
    ok_eq_int(Bytes[2 * PAGE_SIZE], 3);
    KmtStartSeh();
        ProbeForWrite(Bytes + 1, 1, sizeof(ULONG));
    KmtEndSeh(STATUS_DATATYPE_MISALIGNMENT);

    Middle = Bytes + PAGE_SIZE;
    Size = PAGE_SIZE;
    Status = ZwProtectVirtualMemory(NtCurrentProcess(), &Middle, &Size, PAGE_READONLY, &OldProtection);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        KmtStartSeh();
            ProbeForWrite(Bytes + PAGE_SIZE - 1, PAGE_SIZE + 2, 1);
        KmtEndSeh(STATUS_ACCESS_VIOLATION);
    }

    Size = 0;
    Status = ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
    ok_eq_hex(Status, STATUS_SUCCESS);
}
