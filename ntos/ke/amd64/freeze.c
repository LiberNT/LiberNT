/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later),
 *              with portions under MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     amd64 processor freeze and thaw for the kernel debugger, with bounded waits
 * COPYRIGHT:   Copyright 2023-2024 Timo Kreuzer <timo.kreuzer@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

PKPRCB KiFreezeOwner;
static PKPRCB KiFreezeActiveSetOwner;
static volatile LONG64 KiFreezeEpoch;

/* How long a freeze, a thaw or the active set may keep a processor waiting */
#define KI_FREEZE_WAIT_SECONDS 10

typedef struct _KI_FREEZE_WAIT
{
    ULONG64 Start;
    ULONG64 Now;
    ULONG64 Frequency;
    ULONG64 Epoch;
    BOOLEAN Valid;
} KI_FREEZE_WAIT;

static VOID KiFreezeWaitForThaw(_In_ PKPRCB CurrentPrcb);

static VOID
KiNoteFreezeEpoch(VOID)
{
    InterlockedIncrement64(&KiFreezeEpoch);
}

ULONG64
KiQueryFreezeEpoch(VOID)
{
    return (ULONG64)InterlockedCompareExchange64(&KiFreezeEpoch, 0, 0);
}

BOOLEAN
KiIsFreezeActive(VOID)
{
    return InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeOwner,
                                             NULL,
                                             NULL) != NULL;
}

BOOLEAN
NTAPI
KxIsFreezeOwner(
    _In_ PKPRCB Prcb)
{
    return KiFreezeOwner == Prcb;
}

/* After a failed freeze only the processor that owns the stop goes on; any other one halts */
static BOOLEAN
KiFreezeFailureRequiresReturn(
    _In_ PKPRCB Prcb)
{
    if (!KiHasFreezeFailure())
        return FALSE;
    if (KiIsBugCheckEntryOwner(Prcb))
        return TRUE;
    for (;;)
        HalHaltSystem();
}

/* Not counted while the debugger holds the machine or timing is relaxed; starts over when another freeze begins */
static BOOLEAN
KiFreezeWaitExpired(
    _Inout_ KI_FREEZE_WAIT *Wait)
{
    LARGE_INTEGER Counter, Frequency;
    ULONG64 Before, After;

    if (KiRelaxedTiming || KdEnteredDebugger)
    {
        Wait->Valid = FALSE;
        return FALSE;
    }

    Before = KiQueryFreezeEpoch();
    Counter = KeQueryPerformanceCounter(&Frequency);
    After = KiQueryFreezeEpoch();
    if (Before != After || Frequency.QuadPart <= 0)
    {
        Wait->Valid = FALSE;
        return FALSE;
    }

    Wait->Now = (ULONG64)Counter.QuadPart;
    Wait->Frequency = (ULONG64)Frequency.QuadPart;
    if (!Wait->Valid || Wait->Epoch != After || Wait->Now < Wait->Start)
    {
        Wait->Start = Wait->Now;
        Wait->Epoch = After;
        Wait->Valid = TRUE;
        return FALSE;
    }

    return (Wait->Now - Wait->Start) / Wait->Frequency >= KI_FREEZE_WAIT_SECONDS;
}

/* Answers TRUE when the caller is to stop waiting: it owns the stop and carries on with it */
static BOOLEAN
KiFreezeWaitFailed(
    _In_ PKPRCB Prcb,
    _Inout_ KI_FREEZE_WAIT *Wait)
{
    if (KiFreezeFailureRequiresReturn(Prcb))
        return TRUE;
    if (KiRelaxedTiming || KdEnteredDebugger ||
        KiQueryFreezeEpoch() != Wait->Epoch)
    {
        Wait->Valid = FALSE;
        return FALSE;
    }

    KiSetFreezeFailure();
    if (KiIsBugCheckEntryOwner(Prcb))
        return TRUE;

    KeBugCheckEx(IPI_WATCHDOG_TIMEOUT,
                 Wait->Frequency,
                 Wait->Now,
                 Wait->Start,
                 0);
}

BOOLEAN
KiProcessorFreezeHandler(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKPRCB CurrentPrcb = KeGetCurrentPrcb();

    if ((CurrentPrcb == NULL) ||
        (TrapFrame == NULL) ||
        (CurrentPrcb->IpiFrozen != IPI_FROZEN_STATE_TARGET_FREEZE))
    {
        return FALSE;
    }

    if (KiIsBugCheckEntryOwner(CurrentPrcb))
        return TRUE;

    /* This processor is inside the KD port critical section without owning
     * the freeze (KdpPrint / KdPollBreakIn take KdpDebuggerLock without
     * freezing).  Freezing it here leaves the port lock held by a frozen
     * CPU: the freeze owner then fails its try-lock in KdEnterDebugger
     * ("Port lock was not acquired!") and both CPUs drive the transport.
     * Leave the request pending; the lock release path completes it
     * through KiFreezeIfRequested a few microseconds later. */
    if (KdpPortOwnerPrcb == CurrentPrcb)
    {
        return TRUE;
    }

    /* Claim the request, but do not publish a stable context before saving it. */
    if (InterlockedCompareExchange((PLONG)&CurrentPrcb->IpiFrozen, IPI_FROZEN_STATE_SAVING, IPI_FROZEN_STATE_TARGET_FREEZE) !=
        IPI_FROZEN_STATE_TARGET_FREEZE)
    {
        return FALSE;
    }

    KiSaveProcessorState(TrapFrame, ExceptionFrame);
    KeMemoryBarrier();

    /* The owner may consume ProcessorState only after this publication. */
    InterlockedExchange((PLONG)&CurrentPrcb->IpiFrozen, IPI_FROZEN_STATE_FROZEN);

    KiFreezeWaitForThaw(CurrentPrcb);

    KiRestoreProcessorState(TrapFrame, ExceptionFrame);

    CurrentPrcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;

    return TRUE;
}

/* 0 until probed, 1 when a write to the monitored line wakes MWAIT here, 2 when it does not */
static volatile LONG KiFreezeMwaitState;

static BOOLEAN
KiFreezeCanMwait(VOID)
{
    INT Registers[4];
    ULONG Family, Model;
    BOOLEAN Intel;
    LONG State = InterlockedCompareExchange(&KiFreezeMwaitState, 0, 0);

    if (State != 0)
        return State == 1;

    __cpuid(Registers, 0);
    Intel = (Registers[1] == 0x756E6547 && Registers[3] == 0x49656E69 && Registers[2] == 0x6C65746E);
    __cpuid(Registers, 1);
    Family = (Registers[0] >> 8) & 0xF;
    Model = (Registers[0] >> 4) & 0xF;
    if (Family == 0x6 || Family == 0xF)
        Model |= ((Registers[0] >> 16) & 0xF) << 4;

    /* Goldmont does not leave MWAIT when the monitored line is written */
    State = ((Registers[2] & (1 << 3)) && !(Intel && Family == 0x6 && Model == 0x5C)) ? 1 : 2;
    InterlockedExchange(&KiFreezeMwaitState, State);
    return State == 1;
}

static VOID
KiFreezeArmMonitor(
    _In_ volatile ULONG *Address)
{
    /* Some processors arm the monitor only for a line that is not cached */
#if defined(__GNUC__)
    __asm__ __volatile__("mfence\n\tclflush (%0)\n\tmfence" :: "r"(Address) : "memory");
    __asm__ __volatile__("monitor" :: "a"(Address), "c"(0), "d"(0) : "memory");
#else
    _mm_mfence();
    _mm_clflush((const void *)Address);
    _mm_mfence();
    _mm_monitor((const void *)Address, 0, 0);
#endif
}

static VOID
KiFreezeMwait(VOID)
{
#if defined(__GNUC__)
    __asm__ __volatile__("mwait" :: "a"(0), "c"(0) : "memory");
#else
    _mm_mwait(0, 0);
#endif
}

/* A frozen processor sleeps until its IpiFrozen line is written: write it without changing it */
VOID
KiWakeFrozenProcessor(
    _In_ PKPRCB Prcb)
{
    ASSERT(Prcb != NULL);

    if (*(volatile PKPRCB *)&KiFreezeOwner == NULL)
        return;
    if (Prcb->IpiFrozen == IPI_FROZEN_STATE_RUNNING)
        return;

    InterlockedOr((PLONG)&Prcb->IpiFrozen, 0);
}

static VOID
KiServiceFrozenTlbRequests(
    _In_ PKPRCB CurrentPrcb)
{
    for (ULONG Source = 0; Source < KeProcessorCount; Source++)
    {
        if (Source != CurrentPrcb->Number)
            MiAmd64ProcessTlbRequest(Source);
    }
}

/* The debugger lets the machine go through its owner. After a switch this word is no longer ours: the debugger may be back already */
static VOID
KiEndKdProcessorTurn(
    _In_ PKPRCB CurrentPrcb,
    _In_ KCONTINUE_STATUS ContinueStatus)
{
    if (ContinueStatus != ContinueSuccess && ContinueStatus != ContinueError)
        return;

    InterlockedExchange((PLONG)&CurrentPrcb->IpiFrozen, IPI_FROZEN_STATE_FROZEN);
    InterlockedExchange((PLONG)&KiFreezeOwner->IpiFrozen, IPI_FROZEN_STATE_THAW);
}

/* Frozen wait shared by the NMI path and the deferred path: wait until the
 * owner thaws us, servicing a Kd processor switch while frozen. */
static VOID
KiFreezeWaitForThaw(
    _In_ PKPRCB CurrentPrcb)
{
    BOOLEAN Mwait = KiFreezeCanMwait();

    while (CurrentPrcb->IpiFrozen != IPI_FROZEN_STATE_THAW)
    {
        if (KiFreezeFailureRequiresReturn(CurrentPrcb))
            return;

        if (CurrentPrcb->IpiFrozen & IPI_FROZEN_FLAG_ACTIVE)
        {
            KCONTINUE_STATUS ContinueStatus;

            ContinueStatus = KdReportProcessorChange();

            KiEndKdProcessorTurn(CurrentPrcb, ContinueStatus);
        }

        /* Armed before the mailboxes are read: a request posted after the read writes this line */
        if (Mwait)
            KiFreezeArmMonitor(&CurrentPrcb->IpiFrozen);

        KiServiceFrozenTlbRequests(CurrentPrcb);

        YieldProcessor();
        KeMemoryBarrier();

        if (Mwait && CurrentPrcb->IpiFrozen == IPI_FROZEN_STATE_FROZEN)
            KiFreezeMwait();
    }
}

/* Complete a freeze request that KiProcessorFreezeHandler deferred because
 * this processor was inside the KD port critical section.  There is no trap
 * frame here: the published context is the caller's own register state. */
VOID
NTAPI
KiFreezeIfRequested(VOID)
{
    PKPRCB CurrentPrcb = KeGetCurrentPrcb();
    BOOLEAN Enable;

    if (CurrentPrcb->IpiFrozen != IPI_FROZEN_STATE_TARGET_FREEZE)
    {
        return;
    }

    if (KiIsBugCheckEntryOwner(CurrentPrcb))
        return;

    /* Same rule as the NMI path: never freeze while holding the KD port.
     * The port release path calls us again once the lock is dropped. */
    if (KdpPortOwnerPrcb == CurrentPrcb)
    {
        return;
    }

    Enable = KeDisableInterrupts();
    if (InterlockedCompareExchange((PLONG)&CurrentPrcb->IpiFrozen, IPI_FROZEN_STATE_SAVING, IPI_FROZEN_STATE_TARGET_FREEZE) ==
        IPI_FROZEN_STATE_TARGET_FREEZE)
    {
        RtlCaptureContext(&CurrentPrcb->ProcessorState.ContextFrame);
        KiSaveProcessorControlState(&CurrentPrcb->ProcessorState);
        CurrentPrcb->ProcessorState.ContextFrame.Dr0 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr0;
        CurrentPrcb->ProcessorState.ContextFrame.Dr1 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr1;
        CurrentPrcb->ProcessorState.ContextFrame.Dr2 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr2;
        CurrentPrcb->ProcessorState.ContextFrame.Dr3 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr3;
        CurrentPrcb->ProcessorState.ContextFrame.Dr6 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr6;
        CurrentPrcb->ProcessorState.ContextFrame.Dr7 = CurrentPrcb->ProcessorState.SpecialRegisters.KernelDr7;
        KeMemoryBarrier();

        /* The owner may consume ProcessorState only after this publication. */
        InterlockedExchange((PLONG)&CurrentPrcb->IpiFrozen, IPI_FROZEN_STATE_FROZEN);

        KiFreezeWaitForThaw(CurrentPrcb);

        KiRestoreProcessorControlState(&CurrentPrcb->ProcessorState);

        CurrentPrcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    }
    KeRestoreInterrupts(Enable);
}

static
BOOLEAN
KiAcquireFreezeActiveSet(
    _In_ PKPRCB Prcb)
{
    KI_FREEZE_WAIT Wait = {0};

    ASSERT(Prcb != NULL);
    ASSERT(Prcb == KeGetCurrentPrcb());

    if (KiFreezeFailureRequiresReturn(Prcb))
        return FALSE;

    if (InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner,
                                          NULL,
                                          NULL) == Prcb)
        return FALSE;

    while (InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner,
                                             Prcb,
                                             NULL) != NULL)
    {
        if (KiFreezeFailureRequiresReturn(Prcb))
            return FALSE;
        if (KiFreezeWaitExpired(&Wait) &&
            InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner,
                                              NULL,
                                              NULL) != NULL &&
            KiFreezeWaitFailed(Prcb, &Wait))
            return FALSE;
        YieldProcessor();
    }

    return TRUE;
}

static
VOID
KiReleaseFreezeActiveSet(
    _In_ PKPRCB Prcb,
    _In_ BOOLEAN Acquired)
{
    ASSERT(Prcb == KeGetCurrentPrcb());
    ASSERT(KiFreezeActiveSetOwner == Prcb);

    if (Acquired)
        InterlockedExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner, NULL);
}

/* Active means the processor can take an IPI, and a frozen machine takes no new processor */
CODE_SEG("INIT")
VOID
NTAPI
KiPublishActiveProcessor(
    _In_ PKPRCB Prcb)
{
    BOOLEAN Acquired;

    ASSERT(Prcb != NULL);
    ASSERT(Prcb == KeGetCurrentPrcb());

    for (;;)
    {
        Acquired = KiAcquireFreezeActiveSet(Prcb);
        if (KiHasFreezeFailure())
        {
            for (;;)
                HalHaltSystem();
        }
        ASSERT(Acquired);

        if (InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeOwner,
                                              NULL,
                                              NULL) == NULL)
        {
            KiActivateProcessor(Prcb);
            KiReleaseFreezeActiveSet(Prcb, Acquired);
            break;
        }

        KiReleaseFreezeActiveSet(Prcb, Acquired);
        YieldProcessor();
    }
}

/* Mark, send to and wait for one snapshot of the published, active processors */
static
VOID
KiFreezeTargetSet(
    _In_ PKPRCB CurrentPrcb,
    _Out_writes_(KE_MAXIMUM_GROUPS) KAFFINITY *Targets)
{
    ULONG Index;
    PKPRCB TargetPrcb;

    KiClearProcessorSet(Targets);
    for (Index = 0; Index < KeProcessorCount; Index++)
    {
        TargetPrcb = KiProcessorBlock[Index];
        if (TargetPrcb == NULL || TargetPrcb == CurrentPrcb)
            continue;

        if (!KiIsProcessorInSet(KeActiveProcessors.Bitmap, Index))
            continue;

        KiAddProcessorToSet(Targets, Index);
    }
}

VOID
NTAPI
KxFreezeExecution(VOID)
{
    PKPRCB CurrentPrcb = KeGetCurrentPrcb();
    BOOLEAN ReacquireActiveSet = FALSE;
    BOOLEAN Acquired;
    KI_PROCESSOR_SET Targets;
    KI_FREEZE_WAIT Wait = {0};

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;

    if (KiFreezeOwner == CurrentPrcb)
    {
        return;
    }

    while (InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeOwner, CurrentPrcb, NULL))
    {
        /* The owner snapshots under the active set: do not hold it while waiting for that owner */
        if (!ReacquireActiveSet &&
            InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner,
                                              NULL,
                                              NULL) == CurrentPrcb)
        {
            InterlockedExchangePointer((volatile PVOID *)&KiFreezeActiveSetOwner, NULL);
            ReacquireActiveSet = TRUE;
        }

        /* Someone else was faster. We expect an NMI to freeze any time.
           Spin here until the freeze owner is available, completing the
           freeze ourselves if that NMI never arrives. */
        while (KiFreezeOwner != NULL)
        {
            if (KiFreezeFailureRequiresReturn(CurrentPrcb))
                return;
            if (KiFreezeWaitExpired(&Wait) &&
                InterlockedCompareExchangePointer((volatile PVOID *)&KiFreezeOwner,
                                                  NULL,
                                                  NULL) != NULL &&
                KiFreezeWaitFailed(CurrentPrcb, &Wait))
                return;
            KiFreezeIfRequested();
            YieldProcessor();
            KeMemoryBarrier();
        }
    }

    KiNoteFreezeEpoch();

    KiSaveProcessorControlState(&CurrentPrcb->ProcessorState);

    CurrentPrcb->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;

    /* No processor becomes active between the snapshot and the thaw */
    Acquired = KiAcquireFreezeActiveSet(CurrentPrcb);
    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;
    KiFreezeTargetSet(CurrentPrcb, Targets);
    Wait.Valid = FALSE;
    KiReleaseFreezeActiveSet(CurrentPrcb, Acquired && !ReacquireActiveSet);

    /* Mark exactly the snapshot */
    for (ULONG i = 0; i < KeProcessorCount; i++)
    {
        PKPRCB TargetPrcb = KiProcessorBlock[i];
        if (KiFreezeFailureRequiresReturn(CurrentPrcb))
            return;
        if (TargetPrcb == NULL || !KiIsProcessorInSet(Targets, i))
            continue;

        /* Only the active processor may change another processor's IpiFrozen */
        ASSERT(TargetPrcb->IpiFrozen == IPI_FROZEN_STATE_RUNNING);

        RtlZeroMemory(&TargetPrcb->ProcessorState.ContextFrame, sizeof(TargetPrcb->ProcessorState.ContextFrame));
        KeMemoryBarrier();

        TargetPrcb->IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
    }

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;

    /* Send the freeze IPI to exactly the same set */
    for (ULONG i = 0; i < KeProcessorCount; i++)
    {
        if (KiIsProcessorInSet(Targets, i))
            KiIpiSendProcessor(i, IPI_FREEZE);
    }

    /* Wait for exactly the same set to be frozen */
    for (ULONG i = 0; i < KeProcessorCount; i++)
    {
        PKPRCB TargetPrcb = KiProcessorBlock[i];
        if (TargetPrcb == NULL || !KiIsProcessorInSet(Targets, i))
            continue;

        while (TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_FROZEN)
        {
            BOOLEAN StopOwnerPending = FALSE;

            if (KiFreezeFailureRequiresReturn(CurrentPrcb))
                return;

            /* The processor that owns the stop never freezes: leave the machine to it now rather than after the watchdog */
            for (ULONG j = i; j < KeProcessorCount && !StopOwnerPending; j++)
            {
                PKPRCB PendingPrcb = KiProcessorBlock[j];

                StopOwnerPending = PendingPrcb != NULL && KiIsProcessorInSet(Targets, j) &&
                                   KiIsBugCheckEntryOwner(PendingPrcb);
            }

            if (StopOwnerPending)
            {
                KiSetFreezeFailure();
                if (KiFreezeFailureRequiresReturn(CurrentPrcb))
                    return;
            }

            if (KiFreezeWaitExpired(&Wait) &&
                TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_FROZEN &&
                KiFreezeWaitFailed(CurrentPrcb, &Wait))
                return;
            YieldProcessor();
            KeMemoryBarrier();
        }
    }

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;

}

VOID
NTAPI
KxThawExecution(VOID)
{
    PKPRCB CurrentPrcb = KeGetCurrentPrcb();
    KI_FREEZE_WAIT Wait = {0};

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;
    ASSERT(CurrentPrcb->IpiFrozen & IPI_FROZEN_FLAG_ACTIVE);

    /* A processor held in the middle of a timed wait starts it over: how long it was held is not a wait */
    KiNoteFreezeEpoch();

    /* Thaw the marked set, not whatever KeNumberProcessors says now */
    for (ULONG i = 0; i < KeProcessorCount; i++)
    {
        PKPRCB TargetPrcb = KiProcessorBlock[i];
        if (KiFreezeFailureRequiresReturn(CurrentPrcb))
            return;
        if (TargetPrcb == NULL || TargetPrcb == CurrentPrcb)
            continue;

        if (TargetPrcb->IpiFrozen == IPI_FROZEN_STATE_RUNNING)
            continue;

        ASSERT(TargetPrcb->IpiFrozen == IPI_FROZEN_STATE_FROZEN);

        TargetPrcb->IpiFrozen = IPI_FROZEN_STATE_THAW;
    }

    for (ULONG i = 0; i < KeProcessorCount; i++)
    {
        PKPRCB TargetPrcb = KiProcessorBlock[i];
        if (TargetPrcb == NULL || TargetPrcb == CurrentPrcb)
            continue;

        while (TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_RUNNING)
        {
            if (KiFreezeFailureRequiresReturn(CurrentPrcb))
                return;
            if (KiFreezeWaitExpired(&Wait) &&
                TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_RUNNING &&
                KiFreezeWaitFailed(CurrentPrcb, &Wait))
                return;
            YieldProcessor();
            KeMemoryBarrier();
        }
    }

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return;

    KiRestoreProcessorControlState(&CurrentPrcb->ProcessorState);

    CurrentPrcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;

    InterlockedExchangePointer((volatile PVOID *)&KiFreezeOwner, NULL);
}

KCONTINUE_STATUS
NTAPI
KxSwitchKdProcessor(
    _In_ ULONG ProcessorIndex)
{
    PKPRCB CurrentPrcb = KeGetCurrentPrcb();
    PKPRCB TargetPrcb;

    if (KiFreezeFailureRequiresReturn(CurrentPrcb))
        return ContinueSuccess;

    TargetPrcb = (ProcessorIndex < KeProcessorCount) ? KiProcessorBlock[ProcessorIndex] : NULL;

    /* Only a processor that the freeze holds can take over */
    if (TargetPrcb == NULL || TargetPrcb == CurrentPrcb ||
        (TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_FROZEN && TargetPrcb->IpiFrozen != IPI_FROZEN_STATE_OWNER))
    {
        return ContinueProcessorReselected;
    }

    ASSERT(CurrentPrcb->IpiFrozen & IPI_FROZEN_FLAG_ACTIVE);
    InterlockedAnd((PLONG)&CurrentPrcb->IpiFrozen, ~IPI_FROZEN_FLAG_ACTIVE);
    InterlockedOr((PLONG)&TargetPrcb->IpiFrozen, IPI_FROZEN_FLAG_ACTIVE);

    if (KiFreezeOwner != CurrentPrcb)
    {
        return ContinueNextProcessor;
    }

    while (CurrentPrcb->IpiFrozen == IPI_FROZEN_STATE_OWNER)
    {
        if (KiFreezeFailureRequiresReturn(CurrentPrcb))
            return ContinueSuccess;
        KiServiceFrozenTlbRequests(CurrentPrcb);
        YieldProcessor();
        KeMemoryBarrier();
    }

    if (CurrentPrcb->IpiFrozen == IPI_FROZEN_STATE_THAW)
    {
        KdpDprintf("[%u] KxSwitchKdProcessor: ContinueSuccess\n", KeGetCurrentPrcb()->Number);
        CurrentPrcb->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
        return ContinueSuccess;
    }

    ASSERT(CurrentPrcb->IpiFrozen == (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE));

    return ContinueProcessorReselected;
}
