/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a callout on an expanded kernel stack takes page faults wherever that stack lies
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define CALLOUT_DEPTH 6

typedef struct _STACK_CALLOUT
{
    volatile UCHAR *Pages;
    ULONG_PTR OuterLow;
    ULONG_PTR OuterHigh;
    ULONG Level;
    ULONG Moved;
    ULONG Above;
    NTSTATUS Status;
} STACK_CALLOUT, *PSTACK_CALLOUT;

static
VOID
NTAPI
TouchOnNewStack(
    _In_ PVOID Parameter)
{
    PSTACK_CALLOUT Callout = Parameter;
    volatile UCHAR Fill[PAGE_SIZE];
    ULONG Level = Callout->Level;
    ULONG_PTR Low, High;
    NTSTATUS Status;

    IoGetStackLimits(&Low, &High);
    if ((High <= Callout->OuterLow) || (Low >= Callout->OuterHigh)) Callout->Moved++;
    if (Low >= Callout->OuterHigh) Callout->Above++;

    Callout->Pages[Level * PAGE_SIZE] = (UCHAR)(Level + 1);

    RtlFillMemory((PVOID)Fill, sizeof(Fill), (UCHAR)Level);
    if (Level + 1 == CALLOUT_DEPTH) return;

    Callout->Level = Level + 1;
    Status = KeExpandKernelStackAndCallout(TouchOnNewStack, Callout, MAXIMUM_EXPANSION_SIZE);
    if (!NT_SUCCESS(Status)) Callout->Status = Status;
    ok_eq_uint(Fill[Level], Level);
}

static
VOID
NTAPI
CountCallout(
    _In_ PVOID Parameter)
{
    (*(PULONG)Parameter)++;
}

static
VOID
TestSizeLimit(VOID)
{
    ULONG Calls = 0;
    NTSTATUS Status;

    Status = KeExpandKernelStackAndCalloutEx(CountCallout, &Calls, MAXIMUM_EXPANSION_SIZE, TRUE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Calls, 1UL);

    Calls = 0;
    Status = KeExpandKernelStackAndCalloutEx(CountCallout, &Calls, MAXIMUM_EXPANSION_SIZE + 1, TRUE, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_ulong(Calls, 0UL);

    Calls = 0;
    Status = KeExpandKernelStackAndCalloutEx(CountCallout, &Calls, KERNEL_LARGE_STACK_SIZE, TRUE, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_ulong(Calls, 0UL);

    Calls = 0;
    Status = KeExpandKernelStackAndCallout(CountCallout, &Calls, MAXIMUM_EXPANSION_SIZE + 1);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_ulong(Calls, 0UL);
}

typedef struct _IRQL_CALLOUT
{
    ULONG Calls;
    KIRQL Irql;
    ULONG_PTR OuterLow;
    ULONG_PTR OuterHigh;
    BOOLEAN Moved;
} IRQL_CALLOUT, *PIRQL_CALLOUT;

static
VOID
NTAPI
IrqlCallout(
    _In_ PVOID Parameter)
{
    PIRQL_CALLOUT Callout = Parameter;
    ULONG_PTR Low, High;

    Callout->Calls++;
    Callout->Irql = KeGetCurrentIrql();
    IoGetStackLimits(&Low, &High);
    Callout->Moved = (High <= Callout->OuterLow) || (Low >= Callout->OuterHigh);
}

static
NTSTATUS
CalloutAtDispatch(
    _Inout_ PIRQL_CALLOUT Callout,
    _In_ SIZE_T Size,
    _In_ BOOLEAN Wait)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    RtlZeroMemory(Callout, sizeof(*Callout));
    Callout->Irql = PASSIVE_LEVEL;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    IoGetStackLimits(&Callout->OuterLow, &Callout->OuterHigh);
    Status = KeExpandKernelStackAndCalloutEx(IrqlCallout, Callout, Size, Wait, NULL);
    KeLowerIrql(OldIrql);
    return Status;
}

static
VOID
TestDispatchLevel(VOID)
{
    IRQL_CALLOUT Callout;
    NTSTATUS Status;

    Status = CalloutAtDispatch(&Callout, 256, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Callout.Calls, 1UL);
    ok_eq_uint(Callout.Irql, DISPATCH_LEVEL);
    ok_eq_bool(Callout.Moved, FALSE);

    Status = CalloutAtDispatch(&Callout, MAXIMUM_EXPANSION_SIZE, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Callout.Calls, 1UL);
    ok_eq_uint(Callout.Irql, DISPATCH_LEVEL);
    ok_eq_bool(Callout.Moved, TRUE);

    Status = CalloutAtDispatch(&Callout, 256, TRUE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_4);
    ok_eq_ulong(Callout.Calls, 0UL);

    Status = CalloutAtDispatch(&Callout, MAXIMUM_EXPANSION_SIZE, TRUE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_4);
    ok_eq_ulong(Callout.Calls, 0UL);

    Status = CalloutAtDispatch(&Callout, MAXIMUM_EXPANSION_SIZE + 1, TRUE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_ulong(Callout.Calls, 0UL);

    Status = CalloutAtDispatch(&Callout, MAXIMUM_EXPANSION_SIZE + 1, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_ulong(Callout.Calls, 0UL);
}

static
VOID
TestZeroSize(VOID)
{
    IRQL_CALLOUT Callout;
    ULONG Calls = 0;
    NTSTATUS Status;

    Status = KeExpandKernelStackAndCalloutEx(CountCallout, &Calls, 0, TRUE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Calls, 1UL);

    Calls = 0;
    Status = KeExpandKernelStackAndCallout(CountCallout, &Calls, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Calls, 1UL);

    Status = CalloutAtDispatch(&Callout, 0, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Callout.Calls, 1UL);
    ok_eq_uint(Callout.Irql, DISPATCH_LEVEL);
}

START_TEST(KeExpandKernelStack)
{
    SIZE_T Size = CALLOUT_DEPTH * PAGE_SIZE;
    STACK_CALLOUT Callout;
    PVOID Base = NULL;
    NTSTATUS Status;
    ULONG Level;

    TestSizeLimit();
    TestDispatchLevel();
    TestZeroSize();

    Status = ZwAllocateVirtualMemory(ZwCurrentProcess(), &Base, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    RtlZeroMemory(&Callout, sizeof(Callout));
    Callout.Pages = Base;
    Callout.Status = STATUS_SUCCESS;
    IoGetStackLimits(&Callout.OuterLow, &Callout.OuterHigh);

    Status = KeExpandKernelStackAndCallout(TouchOnNewStack, &Callout, MAXIMUM_EXPANSION_SIZE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Callout.Status, STATUS_SUCCESS);
    ok(Callout.Moved != 0, "No callout ran on a stack of its own\n");

    for (Level = 0; Level < CALLOUT_DEPTH; Level++)
    {
        ok(Callout.Pages[Level * PAGE_SIZE] == (UCHAR)(Level + 1),
           "Callout %lu wrote 0x%x\n", Level, Callout.Pages[Level * PAGE_SIZE]);
    }

    trace("%lu of %u callout stacks lay above the thread's own\n", Callout.Above, CALLOUT_DEPTH);
    skip(Callout.Above != 0, "No callout stack lay above the thread's own\n");

    Size = 0;
    Status = ZwFreeVirtualMemory(ZwCurrentProcess(), &Base, &Size, MEM_RELEASE);
    ok_eq_hex(Status, STATUS_SUCCESS);
}
