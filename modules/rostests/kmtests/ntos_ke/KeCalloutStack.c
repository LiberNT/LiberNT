/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Callout stack allocation behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (NTAPI *PALLOCATE_EX)(ULONG, UCHAR, PVOID, PVOID *);
typedef PVOID (NTAPI *PALLOCATE)(BOOLEAN);
typedef VOID (NTAPI *PFREE)(PVOID);

static PVOID Routine(PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
NTAPI
CalloutStackWorker(
    _In_opt_ PVOID Parameter)
{
    volatile UCHAR Buffer[0x2000];

    Buffer[0] = 1;
    Buffer[sizeof(Buffer) - 1] = Buffer[0];
    InterlockedIncrement((PLONG)Parameter);
}

START_TEST(KeCalloutStack)
{
    PALLOCATE_EX AllocateEx = Routine(L"KeAllocateCalloutStackEx");
    PALLOCATE Allocate = Routine(L"KeAllocateCalloutStack");
    PFREE Free = Routine(L"KeFreeCalloutStack");
    PVOID Context;
    LONG Calls = 0;
    ULONG Type;

    if (!AllocateEx || !Allocate || !Free)
    {
        skip(FALSE, "callout stack exports missing\n");
        return;
    }

    Context = (PVOID)0x77;
    ok_eq_hex(AllocateEx(3, 1, NULL, &Context), STATUS_INVALID_PARAMETER_1);
    ok_eq_pointer(Context, (PVOID)0x77);
    ok_eq_hex(AllocateEx(0, 0, NULL, &Context), STATUS_INVALID_PARAMETER_2);
    ok_eq_hex(AllocateEx(1, 0, NULL, &Context), STATUS_INVALID_PARAMETER_2);
    ok_eq_hex(AllocateEx(2, 2, NULL, &Context), STATUS_INVALID_PARAMETER_2);
    ok_eq_hex(AllocateEx(2, 0, NULL, &Context), STATUS_INVALID_PARAMETER_2);
    ok_eq_hex(AllocateEx(0, 1, (PVOID)1, &Context), STATUS_INVALID_PARAMETER_3);
    ok_eq_pointer(Context, (PVOID)0x77);

    for (Type = 0; Type <= 2; Type++)
    {
        Context = NULL;
        ok_eq_hex(AllocateEx(Type, 1, NULL, &Context), STATUS_SUCCESS);
        ok(Context != NULL, "type %lu: no context\n", Type);
        if (Context)
        {
            ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0x1000, TRUE, Context),
                      Type == 2 ? STATUS_INVALID_PARAMETER_5 : STATUS_SUCCESS);
            ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0x10000, TRUE, Context),
                      Type == 2 ? STATUS_INVALID_PARAMETER_5 : STATUS_SUCCESS);
            ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0x40000, TRUE, Context),
                      STATUS_INVALID_PARAMETER_3);
            Free(Context);
        }
    }
    Context = NULL;
    ok_eq_hex(AllocateEx(0, 3, NULL, &Context), STATUS_SUCCESS);
    if (Context)
        Free(Context);
    ok_eq_long(Calls, 4L);
    ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0x10000, TRUE, NULL), STATUS_SUCCESS);
    ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0x40000, TRUE, NULL),
              STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(KeExpandKernelStackAndCalloutEx(CalloutStackWorker, (PVOID)&Calls, 0, TRUE, NULL), STATUS_SUCCESS);
    ok_eq_long(Calls, 6L);

    Context = Allocate(FALSE);
    ok(Context != NULL, "normal stack missing\n");
    if (Context)
        Free(Context);
    Context = Allocate(TRUE);
    ok(Context != NULL, "large stack missing\n");
    if (Context)
        Free(Context);
}
