/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Expose checked Alpha logical-priority operations through kernel APIs
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <bugcodes.h>
#include <internal/alpha/interrupt-control.h>

static DECLSPEC_NORETURN VOID KiAlphaIrqlFailure(NTSTATUS Status)
{
    ULONG_PTR Caller = (ULONG_PTR)__builtin_return_address(0);
    ULONG_PTR CurIrql = KeGetPcr()->CurrentIrql;
    if (!NT_SUCCESS(KiAlphaPrepareIrqlFailure())) KiAlphaInterruptControlFailure(Status);
    KeBugCheckEx(Status == STATUS_INVALID_PARAMETER ? IRQL_NOT_GREATER_OR_EQUAL : HAL_INITIALIZATION_FAILED,
                 (ULONG_PTR)(ULONG)Status, Caller, CurIrql, 0);
}

KIRQL NTAPI KeGetCurrentIrql(VOID)
{
    KIRQL Irql;
    NTSTATUS Status = KiAlphaQueryLogicalIrql(&Irql);
    if (!NT_SUCCESS(Status)) KiAlphaIrqlFailure(Status);
    return Irql;
}

VOID NTAPI KeRaiseIrql(KIRQL NewIrql, PKIRQL OldIrql)
{
    NTSTATUS Status = KiAlphaChangeLogicalIrql(NewIrql, TRUE, OldIrql);
    if (!NT_SUCCESS(Status)) KiAlphaIrqlFailure(Status);
}

extern VOID NTAPI KiTimerExpiration(PKDPC Dpc, PVOID DeferredContext, PVOID SystemArgument1, PVOID SystemArgument2);
volatile LONG KiAlphaDpcDrainEnabled = 0;

VOID NTAPI KiAlphaDrainTimerRequest(VOID)
{
    PKPRCB Prcb;
    KIRQL DpcIrql, OldIrql;
    NTSTATUS Status;
    if (!KiAlphaDpcDrainEnabled)
        return;
    Prcb = KeGetCurrentPrcb();
    if (!Prcb || Prcb->DpcRoutineActive || !Prcb->TimerRequest)
        return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return;
    if (NT_SUCCESS(KiAlphaChangeLogicalIrql(DISPATCH_LEVEL, TRUE, &DpcIrql)))
    {
        ULONG_PTR Hand = Prcb->TimerHand;
        Prcb->DpcRoutineActive = TRUE;
        Prcb->TimerRequest = 0;
        KiTimerExpiration(NULL, NULL, (PVOID)Hand, NULL);
        Prcb->DpcRoutineActive = FALSE;
        if (KeGetCurrentIrql() > DpcIrql)
        {
            Status = KiAlphaChangeLogicalIrql(DpcIrql, FALSE, &OldIrql);
            if (!NT_SUCCESS(Status)) KiAlphaIrqlFailure(Status);
        }
    }
}

VOID NTAPI KfLowerIrql(KIRQL NewIrql)
{
    KIRQL OldIrql;
    NTSTATUS Status = KiAlphaChangeLogicalIrql(NewIrql, FALSE, &OldIrql);
    if (!NT_SUCCESS(Status)) KiAlphaIrqlFailure(Status);
    if (KiAlphaDpcDrainEnabled && OldIrql >= DISPATCH_LEVEL && NewIrql == PASSIVE_LEVEL)
        KiAlphaDrainTimerRequest();
}

KIRQL NTAPI KfRaiseIrql(KIRQL NewIrql)
{
    KIRQL OldIrql;
    KeRaiseIrql(NewIrql, &OldIrql);
    return OldIrql;
}

KIRQL NTAPI KeRaiseIrqlToDpcLevel(VOID)
{
    return KfRaiseIrql(DISPATCH_LEVEL);
}

KIRQL NTAPI KeRaiseIrqlToSynchLevel(VOID)
{
    return KfRaiseIrql(SYNCH_LEVEL);
}

KIRQL NTAPI KxRaiseIrql(KIRQL NewIrql)
{
    return KfRaiseIrql(NewIrql);
}

VOID NTAPI KxLowerIrql(KIRQL NewIrql)
{
    KfLowerIrql(NewIrql);
}

KIRQL NTAPI KxRaiseIrqlToDpcLevel(VOID)
{
    return KeRaiseIrqlToDpcLevel();
}
