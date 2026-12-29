/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 processor start, interprocessor requests and processor freeze
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define KI_LA_AP_WAITING 0
#define KI_LA_AP_ONLINE 1
#define KI_LA_AP_ENTERED 2
#define KI_LA_AP_ABANDONED (-1)
#define KI_LA_AP_ENTRY_TIMEOUT 2
#define KI_LA_AP_START_TIMEOUT 10
#define KI_LA_IPI_TB_FLUSH 0x40
#define KI_LA_TB_FLUSH_PAGES 16
#define KI_LA_FREEZE_WAIT_US 1000000

typedef struct _KI_LA_AP
{
    KPCR Pcr;
    ETHREAD Thread;
    PVOID Stack;
    PVOID DpcStack;
    volatile LONG Online;
    volatile LONG Stage;
} KI_LA_AP, *PKI_LA_AP;

static struct
{
    PKIPI_BROADCAST_WORKER Function;
    ULONG_PTR Argument;
    volatile LONG Arriving;
    volatile LONG Remaining;
    volatile LONG Release;
    volatile LONG Busy;
} KiLaGenericCall;

static struct
{
    PVOID Address;
    ULONG Pages;
    volatile LONG Busy;
    volatile LONG64 Pending;
} KiLaTbFlush;

static PKPRCB volatile KiLaFreezeOwner;
static KAFFINITY KiLaFreezeTargetSet;

VOID
NTAPI
KeFlushCurrentTb(VOID)
{
    __asm__ __volatile__("dbar 0\n\tinvtlb 0, $zero, $zero\n\tibar 0" ::: "memory");
}

static
VOID
KiLaFlushLocalTb(_In_opt_ PVOID Address, _In_ ULONG Pages)
{
    ULONG Index;

    if (!Pages || Pages > KI_LA_TB_FLUSH_PAGES)
    {
        KeFlushCurrentTb();
        return;
    }
    __asm__ __volatile__("dbar 0" ::: "memory");
    for (Index = 0; Index < Pages; ++Index)
        KeInvalidateTlbEntry((PUCHAR)Address + (SIZE_T)Index * PAGE_SIZE);
}

DECLSPEC_NORETURN
static
VOID
NTAPI
KiLaStartProcessor(_In_ PKI_LA_AP Ap)
{
    PKPCR Pcr = &Ap->Pcr;
    PKPRCB Prcb = &Pcr->Prcb;
    PKTHREAD Thread = &Ap->Thread.Tcb;
    PKPROCESS Process = (PKPROCESS)KeLoaderBlock->Process;
    ULONG_PTR Value = 0;

    __asm__ __volatile__("csrwr %0, 0x180" : "+r"(Value) :: "memory");
    if (InterlockedCompareExchange(&Ap->Online, KI_LA_AP_ENTERED, KI_LA_AP_WAITING) != KI_LA_AP_WAITING)
    {
        for (;;)
            __asm__ __volatile__("idle 0" ::: "memory");
    }
    KiLaInitializeTrapVector();
    Value = KI_LA_EUEN_FPE;
    __asm__ __volatile__("csrwr %0, 0x2" : "+r"(Value) :: "memory");
    Ap->Stage = 1;

    Thread->ApcState.Process = Process;
    PoInitializePrcb(Prcb);
    KiSaveProcessorControlState(&Prcb->ProcessorState);
    ExInitPoolLookasidePointers();
    KfLowerIrql(APC_LEVEL);
    KeInitializeThread(Process, Thread, NULL, NULL, NULL, NULL, NULL, Ap->Stack);
    Thread->NextProcessor = Prcb->Number;
    Thread->IdealProcessor = Prcb->Number;
    Thread->Priority = 0;
    Thread->State = Running;
    Thread->Running = TRUE;
    RtlZeroMemory(&Thread->Affinity, sizeof(Thread->Affinity));
    KiThreadAffinityMask(Thread) = Prcb->SetMember;
    Thread->WaitIrql = DISPATCH_LEVEL;
    InterlockedOr64((PLONG64)&Process->ActiveProcessors, (LONG64)Prcb->SetMember);
    Ap->Stage = 2;

    ExpInitializeExecutive(Prcb->Number, KeLoaderBlock);
    Ap->Stage = 3;
    KfRaiseIrql(HIGH_LEVEL);
    HalInitializeProcessor(Prcb->Number, KeLoaderBlock);
    Ap->Stage = 4;

    KiProcessorBlock[Prcb->Number] = Prcb;
    InterlockedOr64((PLONG64)&KiNode0.ProcessorMask, (LONG64)Prcb->SetMember);
    InterlockedOr64((PLONG64)&KiIdleSummary[0], (LONG64)Prcb->SetMember);
    KiSetProcessorCount(Prcb->Number + 1);
    InterlockedOr64((PLONG64)&KeActiveProcessors.Bitmap[0], (LONG64)Prcb->SetMember);
    KeFlushCurrentTb();
    InterlockedExchange(&Ap->Online, KI_LA_AP_ONLINE);

    KfLowerIrql(DISPATCH_LEVEL);
    _enable();
    KiIdleLoop();
}

static
VOID
KiLaFreeAp(_In_ PKI_LA_AP Ap)
{
    if (Ap->DpcStack)
        MmDeleteKernelStack(Ap->DpcStack, FALSE);
    if (Ap->Stack)
        MmDeleteKernelStack(Ap->Stack, FALSE);
    ExFreePoolWithTag(Ap, TAG_KERNEL);
}

CODE_SEG("INIT")
VOID
NTAPI
KeStartAllProcessors(VOID)
{
    ULONG Number, Maximum = KeMaximumProcessors;
    PKPROCESS Process = (PKPROCESS)KeLoaderBlock->Process;
    LARGE_INTEGER Start, Now, Frequency;
    KPROCESSOR_STATE State;
    PKI_LA_AP Ap;
    LONG Progress;

    if (KeNumprocSpecified)
        Maximum = min(Maximum, KeNumprocSpecified);
    if (KeBootprocSpecified)
        Maximum = min(Maximum, KeBootprocSpecified);
    for (Number = 1; Number < Maximum; ++Number)
    {
        Ap = ExAllocatePoolZero(NonPagedPool, ROUND_TO_PAGES(sizeof(*Ap)), TAG_KERNEL);
        if (!Ap)
        {
            DPRINT1("LA64 CPU %lu start block allocation failed\n", Number);
            break;
        }
        if (((ULONG_PTR)Ap & (LA64_KPCR_ALIGNMENT - 1)) ||
            !KiLaAllocateInterruptTable(Number) ||
            !(Ap->Stack = MmCreateKernelStack(FALSE, 0)) ||
            !(Ap->DpcStack = MmCreateKernelStack(FALSE, 0)))
        {
            DPRINT1("LA64 CPU %lu start resources failed, block %p\n", Number, Ap);
            KiLaFreeAp(Ap);
            break;
        }

        KiLaInitializePcr(&Ap->Pcr, &Ap->Thread.Tcb, Number, Ap->DpcStack);
        RtlZeroMemory(&State, sizeof(State));
        KiSaveProcessorControlState(&State);
        State.SpecialRegisters.Pgdl = Process->DirectoryTableBase;
        State.SpecialRegisters.Pgdh = Process->DirectoryTableBase;
        State.SpecialRegisters.Asid = 0;
        State.SpecialRegisters.Save[0] = (ULONG_PTR)&Ap->Pcr;
        State.SpecialRegisters.Eentry = (ULONG_PTR)KiLaTrapEntry;
        State.ContextFrame.Pc = (ULONG_PTR)KiLaStartProcessor;
        State.ContextFrame.Sp = (ULONG_PTR)Ap->Stack;
        State.ContextFrame.A0 = (ULONG_PTR)Ap;
        KeMemoryBarrier();
        if (!HalStartNextProcessor(KeLoaderBlock, &State))
        {
            KiLaFreeAp(Ap);
            break;
        }

        Start = KeQueryPerformanceCounter(&Frequency);
        while ((Progress = InterlockedCompareExchange(&Ap->Online, 0, 0)) != KI_LA_AP_ONLINE)
        {
            Now = KeQueryPerformanceCounter(NULL);
            if (Progress == KI_LA_AP_WAITING &&
                Now.QuadPart - Start.QuadPart > Frequency.QuadPart * KI_LA_AP_ENTRY_TIMEOUT &&
                InterlockedCompareExchange(&Ap->Online, KI_LA_AP_ABANDONED, KI_LA_AP_WAITING) == KI_LA_AP_WAITING)
            {
                break;
            }
            if (Now.QuadPart - Start.QuadPart > Frequency.QuadPart * KI_LA_AP_START_TIMEOUT)
                KeBugCheckEx(HAL_INITIALIZATION_FAILED, Number, (ULONG_PTR)Ap, Ap->Stage, 0);
            YieldProcessor();
        }
        if (Progress != KI_LA_AP_ONLINE)
        {
            DPRINT1("LA64 CPU %lu did not enter the kernel\n", Number);
            break;
        }
    }
}

VOID
FASTCALL
KiIpiSend(_In_ KAFFINITY TargetSet, _In_ ULONG IpiRequest)
{
    KAFFINITY Remaining;
    ULONG Number;

    TargetSet &= KeActiveProcessors.Bitmap[0];
    for (Remaining = TargetSet; Remaining; Remaining &= Remaining - 1)
    {
        BitScanForward64(&Number, Remaining);
        ASSERT(KiProcessorBlock[Number] != NULL);
        InterlockedOr(&KiProcessorBlock[Number]->RequestSummary, (LONG)IpiRequest);
    }
    if (TargetSet)
        HalRequestIpi(TargetSet);
}

static
VOID
KiLaFreezeWaitForThaw(_In_ PKPRCB Prcb)
{
    while (Prcb->IpiFrozen != IPI_FROZEN_STATE_THAW)
    {
        if (Prcb->IpiFrozen & IPI_FROZEN_FLAG_ACTIVE)
        {
            KCONTINUE_STATUS ContinueStatus = KdReportProcessorChange();

            Prcb->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
            if (ContinueStatus == ContinueSuccess)
                KiLaFreezeOwner->IpiFrozen = IPI_FROZEN_STATE_THAW;
        }
        YieldProcessor();
        KeMemoryBarrier();
    }
}

static
VOID
KiLaFreezeTarget(_In_opt_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    if (InterlockedCompareExchange((PLONG)&Prcb->IpiFrozen, IPI_FROZEN_STATE_SAVING,
                                   IPI_FROZEN_STATE_TARGET_FREEZE) != IPI_FROZEN_STATE_TARGET_FREEZE)
        return;

    if (TrapFrame)
    {
        KiSaveProcessorState(TrapFrame, ExceptionFrame);
    }
    else
    {
        RtlCaptureContext(&Prcb->ProcessorState.ContextFrame);
        KiSaveProcessorControlState(&Prcb->ProcessorState);
    }
    KeMemoryBarrier();
    InterlockedExchange((PLONG)&Prcb->IpiFrozen, IPI_FROZEN_STATE_FROZEN);
    KiLaFreezeWaitForThaw(Prcb);
    if (TrapFrame)
        KiRestoreProcessorState(TrapFrame, ExceptionFrame);
    Prcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
}

static
VOID
KiLaExecuteGenericCall(_In_opt_ PKTRAP_FRAME TrapFrame)
{
    PKIPI_BROADCAST_WORKER Function;
    ULONG_PTR Argument;

    KeMemoryBarrier();
    Function = KiLaGenericCall.Function;
    Argument = KiLaGenericCall.Argument;
    ASSERT(Function != NULL);
    InterlockedDecrement(&KiLaGenericCall.Arriving);
    while (InterlockedCompareExchange(&KiLaGenericCall.Release, 0, 0) == 0)
        YieldProcessor();
    if (TrapFrame)
        _enable();
    Function(Argument);
    if (TrapFrame)
        _disable();
    InterlockedDecrement(&KiLaGenericCall.Remaining);
}

BOOLEAN
NTAPI
KiIpiServiceRoutine(_In_opt_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    ASSERT(KeGetCurrentIrql() >= IPI_LEVEL);
    if (InterlockedAnd(&Prcb->RequestSummary, ~IPI_FREEZE) & IPI_FREEZE)
        KiLaFreezeTarget(TrapFrame, ExceptionFrame);
    else if (Prcb->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE)
        KiLaFreezeTarget(TrapFrame, ExceptionFrame);
    if (InterlockedAnd(&Prcb->RequestSummary, ~KI_LA_IPI_TB_FLUSH) & KI_LA_IPI_TB_FLUSH)
    {
        KiLaFlushLocalTb(KiLaTbFlush.Address, KiLaTbFlush.Pages);
        InterlockedAnd64(&KiLaTbFlush.Pending, ~(LONG64)Prcb->SetMember);
    }
    if (InterlockedAnd(&Prcb->RequestSummary, ~IPI_APC) & IPI_APC)
        KiLaRequestSoftwareInterrupt(APC_LEVEL);
    if (InterlockedAnd(&Prcb->RequestSummary, ~IPI_DPC) & IPI_DPC)
    {
        KiSetDpcInterruptRequested(Prcb);
        KiLaRequestSoftwareInterrupt(DISPATCH_LEVEL);
    }
    if (InterlockedAnd(&Prcb->RequestSummary, ~IPI_SYNCH_REQUEST) & IPI_SYNCH_REQUEST)
        KiLaExecuteGenericCall(TrapFrame);
    return TRUE;
}

static
VOID
KiLaServiceRequestsWhileWaiting(VOID)
{
    KIRQL OldIrql = KeGetCurrentIrql();
    BOOLEAN Enabled;

    if (OldIrql < IPI_LEVEL)
        OldIrql = KfRaiseIrql(IPI_LEVEL);
    Enabled = KeDisableInterrupts();
    KiIpiServiceRoutine(NULL, NULL);
    KeRestoreInterrupts(Enabled);
    if (OldIrql < IPI_LEVEL)
        KfLowerIrql(OldIrql);
    YieldProcessor();
    KeMemoryBarrier();
}

VOID
NTAPI
KiIpiSendTbFlush(_In_ KAFFINITY Targets, _In_opt_ PVOID Address, _In_ ULONG Pages)
{
    KIRQL OldIrql = KeGetCurrentIrql();
    KAFFINITY Self;

    if (OldIrql < SYNCH_LEVEL)
        KfRaiseIrql(SYNCH_LEVEL);
    Self = KeGetCurrentPrcb()->SetMember;
    Targets &= KeActiveProcessors.Bitmap[0];
    if (Targets & Self)
        KiLaFlushLocalTb(Address, Pages);
    Targets &= ~Self;
    if (Targets)
    {
        while (InterlockedCompareExchange(&KiLaTbFlush.Busy, 1, 0))
            KiLaServiceRequestsWhileWaiting();
        KiLaTbFlush.Address = Address;
        KiLaTbFlush.Pages = Pages;
        InterlockedExchange64(&KiLaTbFlush.Pending, (LONG64)Targets);
        KiIpiSend(Targets, KI_LA_IPI_TB_FLUSH);
        while (InterlockedCompareExchange64(&KiLaTbFlush.Pending, 0, 0))
            KiLaServiceRequestsWhileWaiting();
        InterlockedExchange(&KiLaTbFlush.Busy, 0);
    }
    if (OldIrql < SYNCH_LEVEL)
        KfLowerIrql(OldIrql);
}

VOID
NTAPI
KeFlushProcessTb(VOID)
{
    KiIpiSendTbFlush(KeActiveProcessors.Bitmap[0], NULL, 0);
}

ULONG_PTR
NTAPI
KeIpiGenericCall(
    _In_ PKIPI_BROADCAST_WORKER Function,
    _In_ ULONG_PTR Argument)
{
    KIRQL OldIrql, ExecuteIrql;
    KAFFINITY Targets, Bits;
    ULONG_PTR Result;
    LONG Count = 0;

    ASSERT(Function != NULL);
    ASSERT(KeGetCurrentIrql() < IPI_LEVEL);
    OldIrql = KeGetCurrentIrql();
    if (OldIrql < IPI_LEVEL - 1)
        KfRaiseIrql(IPI_LEVEL - 1);

    while (InterlockedCompareExchange(&KiLaGenericCall.Busy, 1, 0))
        KiLaServiceRequestsWhileWaiting();

    Targets = KeActiveProcessors.Bitmap[0] & ~KeGetCurrentPrcb()->SetMember;
    for (Bits = Targets; Bits; Bits &= Bits - 1)
        ++Count;
    KiLaGenericCall.Function = Function;
    KiLaGenericCall.Argument = Argument;
    KiLaGenericCall.Arriving = Count;
    KiLaGenericCall.Remaining = Count;
    KiLaGenericCall.Release = 0;
    KeMemoryBarrier();
    if (Targets)
        KiIpiSend(Targets, IPI_SYNCH_REQUEST);
    while (InterlockedCompareExchange(&KiLaGenericCall.Arriving, 0, 0))
        KiLaServiceRequestsWhileWaiting();

    ExecuteIrql = KfRaiseIrql(IPI_LEVEL);
    InterlockedExchange(&KiLaGenericCall.Release, 1);
    Result = Function(Argument);
    while (InterlockedCompareExchange(&KiLaGenericCall.Remaining, 0, 0))
    {
        YieldProcessor();
        KeMemoryBarrier();
    }
    KfLowerIrql(ExecuteIrql);
    InterlockedExchange(&KiLaGenericCall.Busy, 0);
    KfLowerIrql(OldIrql);
    return Result;
}

VOID
NTAPI
KxFreezeExecution(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    ULONG Index, Stalls = 0;

    if (KiLaFreezeOwner == Prcb)
        return;

    while (InterlockedCompareExchangePointer((PVOID volatile *)&KiLaFreezeOwner, Prcb, NULL))
    {
        while (KiLaFreezeOwner != NULL)
        {
            KiLaFreezeTarget(NULL, NULL);
            YieldProcessor();
            KeMemoryBarrier();
        }
    }

    Prcb->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
    KiLaFreezeTargetSet = 0;
    for (Index = 0; Index < (ULONG)KeNumberProcessors; ++Index)
    {
        PKPRCB Target = KiProcessorBlock[Index];

        if (!Target || Target == Prcb)
            continue;
        if (KeBugCheckActive && Target->IpiFrozen != IPI_FROZEN_STATE_RUNNING)
            continue;
        RtlZeroMemory(&Target->ProcessorState.ContextFrame, sizeof(Target->ProcessorState.ContextFrame));
        KeMemoryBarrier();
        Target->IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
        KiLaFreezeTargetSet |= Target->SetMember;
    }

    if (KiLaFreezeTargetSet)
        KiIpiSend(KiLaFreezeTargetSet, IPI_FREEZE);

    for (Index = 0; Index < (ULONG)KeNumberProcessors; ++Index)
    {
        PKPRCB Target = KiProcessorBlock[Index];

        if (!Target || !(KiLaFreezeTargetSet & Target->SetMember))
            continue;
        while (Target->IpiFrozen != IPI_FROZEN_STATE_FROZEN)
        {
            if (KeBugCheckActive)
            {
                if (Stalls++ >= KI_LA_FREEZE_WAIT_US)
                {
                    KiLaFreezeTargetSet &= ~Target->SetMember;
                    break;
                }
                KeStallExecutionProcessor(1);
            }
            YieldProcessor();
            KeMemoryBarrier();
        }
    }
}

VOID
NTAPI
KxThawExecution(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    ULONG Index;

    for (Index = 0; Index < (ULONG)KeNumberProcessors; ++Index)
    {
        PKPRCB Target = KiProcessorBlock[Index];

        if (Target && Target != Prcb && (KiLaFreezeTargetSet & Target->SetMember))
            Target->IpiFrozen = IPI_FROZEN_STATE_THAW;
    }
    for (Index = 0; Index < (ULONG)KeNumberProcessors; ++Index)
    {
        PKPRCB Target = KiProcessorBlock[Index];

        if (!Target || Target == Prcb || !(KiLaFreezeTargetSet & Target->SetMember))
            continue;
        while (Target->IpiFrozen != IPI_FROZEN_STATE_RUNNING)
        {
            YieldProcessor();
            KeMemoryBarrier();
        }
    }
    Prcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    InterlockedExchangePointer((PVOID volatile *)&KiLaFreezeOwner, NULL);
}

BOOLEAN
NTAPI
KxIsFreezeOwner(_In_ PKPRCB Prcb)
{
    return KiLaFreezeOwner == Prcb;
}

KCONTINUE_STATUS
NTAPI
KxSwitchKdProcessor(_In_ ULONG ProcessorIndex)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    if (ProcessorIndex >= (ULONG)KeNumberProcessors || !KiProcessorBlock[ProcessorIndex])
        return ContinueSuccess;
    if (KiProcessorBlock[ProcessorIndex] == Prcb)
        return ContinueSuccess;

    Prcb->IpiFrozen &= ~IPI_FROZEN_FLAG_ACTIVE;
    KiProcessorBlock[ProcessorIndex]->IpiFrozen |= IPI_FROZEN_FLAG_ACTIVE;
    if (KiLaFreezeOwner != Prcb)
        return ContinueNextProcessor;
    while (Prcb->IpiFrozen == IPI_FROZEN_STATE_OWNER)
    {
        YieldProcessor();
        KeMemoryBarrier();
    }
    if (Prcb->IpiFrozen == IPI_FROZEN_STATE_THAW)
    {
        Prcb->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
        return ContinueSuccess;
    }
    return ContinueProcessorReselected;
}

BOOLEAN
NTAPI
KiSetClockDeadline(_In_ ULONGLONG InterruptTime)
{
    UNREFERENCED_PARAMETER(InterruptTime);
    return FALSE;
}

CODE_SEG("INIT")
VOID
NTAPI
KiQueryProcessorDomains(_Out_ PKI_PROCESSOR_DOMAINS Domains)
{
    RtlZeroMemory(Domains, sizeof(*Domains));
}

CODE_SEG("INIT")
VOID
NTAPI
KiQueryProcessorEfficiencyClasses(_Out_writes_all_(MAXIMUM_PROCESSORS) PUCHAR EfficiencyClasses)
{
    RtlZeroMemory(EfficiencyClasses, MAXIMUM_PROCESSORS);
}

VOID
NTAPI
KiQueryProcessorTopology(
    _Out_writes_to_opt_(MaxRecords, *RecordCount) PKI_CACHE_RECORD Records,
    _In_ ULONG MaxRecords,
    _Out_ PULONG RecordCount,
    _Out_writes_to_opt_(MaxSets, *SetCount) PKAFFINITY Sets,
    _In_ ULONG MaxSets,
    _Out_ PULONG SetCount)
{
    UNREFERENCED_PARAMETER(Records);
    UNREFERENCED_PARAMETER(MaxRecords);
    UNREFERENCED_PARAMETER(Sets);
    UNREFERENCED_PARAMETER(MaxSets);
    /* TODO: report the CPUCFG cache geometry as cache records */
    *RecordCount = 0;
    *SetCount = 0;
}
