/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     KdRegisterPowerHandler and KdDeregisterPowerHandler behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (NTAPI *PREGISTER)(PVOID, PVOID, PVOID *);
typedef NTSTATUS (NTAPI *PDEREGISTER)(PVOID);

static volatile LONG Calls;

static
VOID
NTAPI
Handler(
    _In_ PVOID Argument1,
    _In_ PVOID Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    InterlockedIncrement(&Calls);
}

START_TEST(KdPowerHandler)
{
    UNICODE_STRING Name;
    PREGISTER pRegister;
    PDEREGISTER pDeregister;
    PVOID First = (PVOID)1, Second = (PVOID)1;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"KdRegisterPowerHandler");
    pRegister = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"KdDeregisterPowerHandler");
    pDeregister = MmGetSystemRoutineAddress(&Name);
    if (!pRegister || !pDeregister)
    {
        skip(FALSE, "debugger power handler routines missing\n");
        return;
    }

    Status = pRegister((PVOID)Handler, (PVOID)0x1234, &First);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(First != NULL && First != (PVOID)1, "handle %p\n", First);
    Status = pRegister((PVOID)Handler, NULL, &Second);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Second != NULL && Second != (PVOID)1 && Second != First, "handles %p %p\n", First, Second);
    ok_eq_long(Calls, 0L);

    ok_eq_hex(pDeregister(First), STATUS_SUCCESS);
    ok_eq_hex(pDeregister(First), STATUS_NOT_FOUND);
    ok_eq_hex(pDeregister((PVOID)0x1000), STATUS_NOT_FOUND);
    ok_eq_hex(pDeregister(Second), STATUS_SUCCESS);
    ok_eq_long(Calls, 0L);
}
