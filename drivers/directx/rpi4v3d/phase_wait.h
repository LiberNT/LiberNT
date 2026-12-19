/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     One-shot core interrupt assistance for the passive queue worker
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

static VOID NTAPI
V3dPhaseWake(PKDPC Dpc, PVOID Context, PVOID Arg1, PVOID Arg2)
{
    V3D42_ADAPTER *A = Context;
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    KeSetEvent(&A->PhaseEvent, IO_NO_INCREMENT, FALSE);
}

static BOOLEAN APIENTRY
V3dInterrupt(PVOID Context, ULONG Message)
{
    V3D42_ADAPTER *A = Context;
    if (!A || Message || !A->ArmedSource) return FALSE;
    ULONG Source = A->ArmedSource;
    PULONG Core = A->Hardware.Core;
    ULONG Pending = READ_REGISTER_ULONG(Core + Ct1IrqStatus / 4);
    if (Pending == MAXULONG || !(Pending & Source)) return FALSE;
    /* Mask, not W1C: RunQueues owns the pending snapshot and its restoration. */
    WRITE_REGISTER_ULONG(Core + Ct1IrqMaskSet / 4, Source);
    if (READ_REGISTER_ULONG(Core + Ct1IrqMask / 4) & Source)
        A->ArmedSource = 0;
    else
    {
        WRITE_REGISTER_ULONG(Core + Ct1IrqClear / 4, Source);
        (void)READ_REGISTER_ULONG(Core + Ct1IrqStatus / 4);
        A->PhaseMaskFailed = TRUE;
    }
    KeInsertQueueDpc(&A->PhaseDpc, NULL, NULL);
    return TRUE;
}

static BOOLEAN NTAPI
V3dArmPhase(PVOID Context)
{
    V3D42_EXECUTION *X = Context;
    NT_ASSERT(!X->Adapter->ArmedSource);
    ULONG Pending = V3dRead(X, 1, Ct1IrqStatus);
    if (Pending == MAXULONG) return FALSE;
    if (Pending & X->PhaseSource)
    {
        X->PhaseSource = 0;
        return TRUE;
    }
    X->Adapter->ArmedSource = X->PhaseSource;
    V3dWrite(X, 1, Ct1IrqMaskClear, X->PhaseSource);
    return !(V3dRead(X, 1, Ct1IrqMask) & X->PhaseSource);
}

static BOOLEAN NTAPI
V3dDisarmPhase(PVOID Context)
{
    V3D42_EXECUTION *X = Context;
    V3dWrite(X, 1, Ct1IrqMaskSet, X->PhaseSource);
    X->Adapter->ArmedSource = 0;
    return (V3dRead(X, 1, Ct1IrqMask) & X->PhaseSource) != 0 &&
           V3dRead(X, 1, Ct1IrqStatus) != MAXULONG && !X->Adapter->PhaseMaskFailed;
}

static BOOLEAN
V3dSyncPhase(V3D42_EXECUTION *X, PKSYNCHRONIZE_ROUTINE Routine)
{
    DXGKRNL_INTERFACE *I = &X->Adapter->Interface;
    BOOLEAN Done = FALSE;
    NTSTATUS Status = I->DxgkCbSynchronizeExecution(I->DeviceHandle, Routine, X, 0, &Done);
    return NT_SUCCESS(Status) && Done;
}

static int
V3dWait(void *Context, int Core, unsigned Reg, uint32_t Mask, uint32_t Expected)
{
    V3D42_EXECUTION *X = Context;
    ULONG Source = !Core ? 0 : Reg == Ct1Bfc ? Ct1FlushDone : Reg == Ct1Rfc ? Ct1FrameDone :
                   Reg == Ct1IrqStatus && Expected == Mask &&
                   (Mask == Ct1FlushDone || Mask == Ct1FrameDone) ? Mask : 0;
    BOOLEAN Attempted = FALSE, Matched = FALSE;
    ULONG FastPolls = 50;
    for (;;)
    {
        ULONG Value = V3dRead(X, Core, Reg);
        ULONGLONG Now = KeQueryInterruptTime();
        if (Value == MAXULONG || Now >= X->Deadline) break;
        int Overflow = V3dOverflow(X);
        if (Overflow < 0) break;
        if (Overflow) continue;
        if (Core && Reg == Ct1IrqStatus && (Value & 4)) break;
        if ((Value & Mask) == Expected) { Matched = TRUE; break; }
        if (FastPolls)
        {
            --FastPolls;
            KeStallExecutionProcessor(1);
            continue;
        }
        if (Source && !Attempted)
        {
            Attempted = TRUE;
            X->PhaseSource = Source;
            KeClearEvent(&X->Adapter->PhaseEvent);
            if (!V3dSyncPhase(X, V3dArmPhase)) break;
            if (!X->PhaseSource) Source = 0;
            continue;
        }
        LARGE_INTEGER Interval;
        Interval.QuadPart = -(LONGLONG)min(X->Deadline - Now, 10000);
        if (Source)
            KeWaitForSingleObject(&X->Adapter->PhaseEvent, Executive, KernelMode, FALSE, &Interval);
        else
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
    if (Attempted && Source && !V3dSyncPhase(X, V3dDisarmPhase))
    {
        /* Disconnection during rundown: mask even if the ISR lock is unavailable. */
        V3dWrite(X, 1, Ct1IrqMaskSet, Source);
        (void)V3dRead(X, 1, Ct1IrqMask);
        return 0;
    }
    return Matched;
}
