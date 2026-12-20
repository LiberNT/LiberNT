/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     PoRegisterCoalescingCallback and PoUnregisterCoalescingCallback behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef VOID (NTAPI *PCOALESCING_CALLBACK)(ULONG, PDEVICE_OBJECT, PVOID);
typedef NTSTATUS (NTAPI *PREGISTER)(PCOALESCING_CALLBACK, BOOLEAN, PVOID *, PVOID);
typedef VOID (NTAPI *PUNREGISTER)(PVOID);

static volatile LONG Calls;
static volatile LONG LastMessage = -1;
static PVOID volatile LastContext;

static
VOID
NTAPI
Callback(
    _In_ ULONG Message,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    InterlockedIncrement(&Calls);
    InterlockedExchange(&LastMessage, (LONG)Message);
    LastContext = Context;
}

START_TEST(PoCoalescingCallback)
{
    UNICODE_STRING Name;
    PREGISTER pRegister;
    PUNREGISTER pUnregister;
    PVOID First = (PVOID)1, Second = (PVOID)1;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"PoRegisterCoalescingCallback");
    pRegister = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"PoUnregisterCoalescingCallback");
    pUnregister = MmGetSystemRoutineAddress(&Name);
    if (!pRegister || !pUnregister)
    {
        skip(FALSE, "coalescing callbacks missing\n");
        return;
    }

    Status = pRegister(Callback, TRUE, &First, (PVOID)0x1234);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(First != NULL && First != (PVOID)1, "registration %p\n", First);
    Status = pRegister(Callback, FALSE, &Second, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Second != NULL && Second != (PVOID)1 && Second != First, "registration %p, first %p\n", Second, First);
    ok_eq_long(Calls, 0L);
    if (NT_SUCCESS(Status))
        pUnregister(Second);
    if (First != NULL && First != (PVOID)1)
        pUnregister(First);
    ok_eq_long(Calls, 0L);
    ok_eq_long(LastMessage, -1L);
    ok_eq_pointer(LastContext, NULL);

    Status = pRegister(Callback, TRUE, &First, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        pUnregister(First);
}
