/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Stopping a thread that runs x64 code through the emulator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <libernt/chpe.h>
#define NDEBUG
#include <debug.h>

static
BOOLEAN
KiChpeRingSuspendDoorbell(
    _In_ PKTHREAD Thread)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;
    CHPE_V2_CPU_AREA_INFO Captured;
    ULONG64 UserSp;
    BOOLEAN Rung = FALSE;

    if (Thread->Teb == NULL || Thread->ChpeDebugReport)
        return FALSE;

    UserSp = KiArm64GetUserTrapFrame(Thread)->Sp;

    _SEH2_TRY
    {
        CpuArea = *(PCHPE_V2_CPU_AREA_INFO volatile *)((PUCHAR)Thread->Teb + CHPE_TEB_CPU_AREA_OFFSET);
        if (CpuArea != NULL)
        {
            ProbeForRead(CpuArea, sizeof(Captured), TYPE_ALIGNMENT(CHPE_V2_CPU_AREA_INFO));
            Captured = *(volatile CHPE_V2_CPU_AREA_INFO *)CpuArea;

            if (Captured.SuspendDoorbell != NULL &&
                (Captured.InSimulation || Captured.InSyscallCallback || Captured.CriticalLockHeld ||
                 (UserSp > Captured.EmulatorStackLimit && UserSp <= Captured.EmulatorStackBase)))
            {
                ProbeForWrite(Captured.SuspendDoorbell, sizeof(ULONG), TYPE_ALIGNMENT(ULONG));
                InterlockedOr((PLONG)Captured.SuspendDoorbell, 1);
                Rung = TRUE;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Rung = FALSE;
    }
    _SEH2_END;

    return Rung;
}

static
VOID
KiChpeSilenceSuspendDoorbell(
    _In_ PKTHREAD Thread)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;
    PULONG Doorbell;

    _SEH2_TRY
    {
        CpuArea = *(PCHPE_V2_CPU_AREA_INFO volatile *)((PUCHAR)Thread->Teb + CHPE_TEB_CPU_AREA_OFFSET);
        ProbeForRead(CpuArea, sizeof(*CpuArea), TYPE_ALIGNMENT(CHPE_V2_CPU_AREA_INFO));
        Doorbell = *(PULONG volatile *)&CpuArea->SuspendDoorbell;
        if (Doorbell != NULL)
        {
            ProbeForWrite(Doorbell, sizeof(ULONG), TYPE_ALIGNMENT(ULONG));
            InterlockedAnd((PLONG)Doorbell, ~1);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

BOOLEAN
NTAPI
KiChpeDeferContextApc(
    _Inout_ PKTHREAD Thread,
    _Inout_ PKAPC Apc)
{
    KLOCK_QUEUE_HANDLE ApcLock;

    ASSERT(Thread == KeGetCurrentThread());

    if (((PETHREAD)Thread)->Terminated || !KiChpeRingSuspendDoorbell(Thread))
        return FALSE;

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);
    Apc->ApcListEntry.Flink = Thread->ChpeDeferredApcs;
    Thread->ChpeDeferredApcs = &Apc->ApcListEntry;
    Thread->ChpeSuspendDeferred = TRUE;
    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return TRUE;
}

BOOLEAN
NTAPI
KiChpeCancelContextApc(
    _Inout_ PKTHREAD Thread,
    _Inout_ PKAPC Apc)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PLIST_ENTRY *Link;
    BOOLEAN Removed = FALSE;

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    for (Link = &Thread->ChpeDeferredApcs; *Link != NULL; Link = &(*Link)->Flink)
    {
        if (*Link == &Apc->ApcListEntry)
        {
            *Link = Apc->ApcListEntry.Flink;
            Removed = TRUE;
            break;
        }
    }

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return Removed;
}

VOID
NTAPI
KiChpeReleaseDeferredApcs(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PLIST_ENTRY Entry;
    PKAPC Apc;

    ASSERT(Thread == KeGetCurrentThread());

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    Thread->ChpeSuspendDeferred = FALSE;

    while (Thread->ChpeDeferredApcs != NULL)
    {
        Entry = Thread->ChpeDeferredApcs;
        Thread->ChpeDeferredApcs = Entry->Flink;
        Apc = CONTAINING_RECORD(Entry, KAPC, ApcListEntry);
        KiInsertQueueApc(Apc, IO_NO_INCREMENT);
    }

    if ((Thread->SuspendCount != 0 || Thread->FreezeCount != 0) &&
        !((PETHREAD)Thread)->Terminated &&
        !Thread->SchedulerApc.Inserted)
        KiInsertQueueApc(&Thread->SchedulerApc, IO_NO_INCREMENT);

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    if (ApcLock.OldIrql == PASSIVE_LEVEL && Thread->SpecialApcDisable == 0 && Thread->ApcState.KernelApcPending)
        KiCheckForKernelApcDelivery();
}

VOID
NTAPI
KiChpeSuspendCheckpoint(
    _In_ PKTHREAD Thread)
{
    if (!Thread->ChpeSuspendDeferred || KiChpeRingSuspendDoorbell(Thread))
        return;

    KiChpeSilenceSuspendDoorbell(Thread);
    KiChpeReleaseDeferredApcs(Thread);
}

BOOLEAN
NTAPI
KiChpeDeferSuspension(
    _Inout_ PKTHREAD Thread)
{
    ASSERT(Thread == KeGetCurrentThread());

    if (Thread->SuspendCount == 0 && Thread->FreezeCount == 0)
        return FALSE;

    if (KiChpeRingSuspendDoorbell(Thread))
    {
        Thread->ChpeSuspendDeferred = TRUE;
        return TRUE;
    }

    KiChpeSuspendCheckpoint(Thread);
    return FALSE;
}
