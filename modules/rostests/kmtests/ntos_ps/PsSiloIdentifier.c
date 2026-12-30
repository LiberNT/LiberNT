/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     PsGetSiloIdentifier and job identifiers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef ULONG (NTAPI *PGET_ID)(PVOID);
typedef PVOID (NTAPI *PGET_SILO)(VOID);
typedef NTSTATUS (NTAPI *PCREATE_JOB)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);

START_TEST(PsSiloIdentifier)
{
    UNICODE_STRING Name;
    PGET_ID pGetId;
    PGET_SILO pHost, pCurrent;
    PCREATE_JOB pCreateJob;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Jobs[2] = { NULL, NULL };
    PVOID Objects[2] = { NULL, NULL };
    ULONG Ids[2] = { 0, 0 };
    ULONG i;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"PsGetSiloIdentifier");
    pGetId = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"PsGetHostSilo");
    pHost = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"PsGetCurrentServerSilo");
    pCurrent = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ZwCreateJobObject");
    pCreateJob = MmGetSystemRoutineAddress(&Name);
    if (!pGetId || !pHost || !pCurrent || !pCreateJob)
    {
        skip(FALSE, "silo routines missing\n");
        return;
    }

    ok_eq_ulong(pGetId(NULL), 0UL);
    ok_eq_pointer(pHost(), NULL);
    ok_eq_pointer(pCurrent(), NULL);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    for (i = 0; i < 2; i++)
    {
        Status = pCreateJob(&Jobs[i], JOB_OBJECT_ALL_ACCESS, &Attributes);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            continue;
        Status = ObReferenceObjectByHandle(Jobs[i], JOB_OBJECT_ALL_ACCESS, NULL, KernelMode, &Objects[i], NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            Ids[i] = pGetId(Objects[i]);
    }
    ok(Ids[0] != 0 && Ids[1] != 0 && Ids[0] != Ids[1], "job ids %lu %lu\n", Ids[0], Ids[1]);
    ok(Ids[0] % 4 == 0 && Ids[1] % 4 == 0, "job ids %lu %lu\n", Ids[0], Ids[1]);
    trace("job ids %lu %lu\n", Ids[0], Ids[1]);

    for (i = 0; i < 2; i++)
    {
        if (Objects[i])
            ObDereferenceObject(Objects[i]);
        if (Jobs[i])
            ZwClose(Jobs[i]);
    }
}
