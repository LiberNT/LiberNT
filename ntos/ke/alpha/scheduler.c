/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bridge boot-owned scheduler handoff and delayed exception retirement
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "switch.h"
#include "pseh-thread.h"
#include <ndk/halfuncs.h>
#include <ndk/pstypes.h>
#include <ndk/extypes.h>
#include <internal/alpha/ke.h>
#include <internal/alpha/interrupt-control.h>

extern VOID NTAPI KiAlphaSwapKernelStack(PKTHREAD, PKTHREAD, PKPCR);
extern VOID NTAPI KiSwapProcess(PKPROCESS, PKPROCESS);
extern PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
extern LIST_ENTRY PspReaperListHead;
extern EX_WORK_QUEUE ExWorkerQueue[MaximumWorkQueue];
extern VOID FASTCALL KiQueueThreadForReaping(PKTHREAD);
extern VOID FASTCALL KiDeferredReadyThread(PKTHREAD);

extern VOID KiAlphaPrintHexLine(PCSTR Label, ULONG64 Value);

static DECLSPEC_NORETURN VOID SchedulerFailure(NTSTATUS Status)
{
    ULONG64 Caller = (ULONG64)(ULONG_PTR)__builtin_return_address(0);
    (void)KiAlphaSaveAndDisableInterrupts();
    KiAlphaPrintHexLine("SCHED_FAIL caller=", Caller);
    KiAlphaPrintHexLine("SCHED_FAIL status=", (ULONG64)(ULONG)Status);
    KiAlphaInterruptControlFailure(Status);
}

static BOOLEAN SchedulerSwitchAllowed(VOID)
{
    return NT_SUCCESS(KiAlphaCheckThreadSwitch()) && KeNumberProcessors >= 1;
}

static BOOLEAN BeginSchedulerSwitch(VOID)
{
    return KeNumberProcessors >= 1 && NT_SUCCESS(KiAlphaBeginThreadSwitch());
}

static BOOLEAN ActiveSwitchAllowed(VOID)
{
    return NT_SUCCESS(KiAlphaCheckActiveThreadSwitch()) && KeNumberProcessors >= 1;
}

static BOOLEAN ResidentSpan(ULONG_PTR Address, SIZE_T Size)
{
    const ULONG_PTR Base = UINT64_C(0xfffffc0000000000), Limit = UINT64_C(0xfffffffffffff000);
    return Address >= Base && Address < Limit && Size <= Limit - Address;
}

static BOOLEAN ReaperQueueAllowed(PKTHREAD Incoming)
{
    PEX_WORK_QUEUE Work = &ExWorkerQueue[HyperCriticalWorkQueue];
    PKQUEUE Queue = &Work->WorkerQueue;
    PLIST_ENTRY Head = &Queue->Header.WaitListHead, Entry, Following;
    PKTHREAD Candidate = NULL;
    ULONG Count = 0;
    BOOLEAN Wake;
    if (PspReaperListHead.Flink) return TRUE;
    if ((Queue->Header.Type & KOBJECT_TYPE_MASK) != QueueObject || Queue->Header.Abandoned ||
        Queue->MaximumCount == 0 || Queue->MaximumCount > MAXIMUM_PROCESSORS ||
        Queue->CurrentCount > Queue->MaximumCount ||
        KiProcessorBlock[KeGetCurrentProcessorNumber()] != KeGetCurrentPrcb()) return FALSE;
    Wake = Queue->CurrentCount < Queue->MaximumCount &&
           (Incoming->Queue != Queue || Incoming->WaitReason != WrQueue);
    Following = Head;
    Entry = Head->Blink;
    while (Entry != Head)
    {
        PKWAIT_BLOCK Block;
        PKTHREAD Thread;
        if (++Count > Work->Info.WorkerCount || !ResidentSpan((ULONG_PTR)Entry, sizeof(*Entry)) ||
            Entry->Flink != Following) return FALSE;
        Block = CONTAINING_RECORD(Entry, KWAIT_BLOCK, WaitListEntry);
        if (!ResidentSpan((ULONG_PTR)Block, sizeof(*Block)) || Block->WaitType != WaitDequeue) return FALSE;
        Thread = Block->Thread;
        if (!ResidentSpan((ULONG_PTR)Thread, sizeof(*Thread))) return FALSE;
        if (Wake && !Candidate && Thread->State == Waiting && Block->BlockState == WaitBlockActive)
        {
            if (Block != &Thread->WaitBlock[0] || Thread->WaitBlockList != Block || Thread->WaitBlockCount != 1 ||
                Block->Object != Queue || Thread->Queue != Queue || Thread->WaitReason != WrQueue ||
                Thread->WaitMode != KernelMode || Thread->PreviousMode != KernelMode || !Thread->KernelStackResident ||
                Thread->TimerActive || Thread->Timer.Header.Inserted ||
                Thread->ApcState.Process != Thread->Process ||
                !ResidentSpan((ULONG_PTR)CONTAINING_RECORD(Thread->Process, EPROCESS, Pcb), sizeof(EPROCESS)))
                return FALSE;
            Candidate = Thread;
        }
        Following = Entry;
        Entry = Entry->Blink;
    }
    return Head->Flink == Following;
}

static VOID CompleteSwitch(PKTHREAD Old, PKTHREAD Next)
{
    BOOLEAN Reap = Old->State == Terminated;
    BOOLEAN ReadyTransition;
    (void)ReaperQueueAllowed;
    if (!ActiveSwitchAllowed())
        SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    Next->Running = TRUE;
    KeMemoryBarrier();
    while (InterlockedExchange((PLONG)&Old->ThreadLock, 1) != 0)
        KeMemoryBarrier();
    if (!Old->Running) SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    ReadyTransition = Old->ReadyTransition;
    Old->ReadyTransition = FALSE;
    KeMemoryBarrier();
    Old->Running = FALSE;
    KeMemoryBarrier();
    InterlockedExchange((PLONG)&Old->ThreadLock, 0);
    if (!NT_SUCCESS(KiAlphaFinishThreadSwitch()))
        SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    if (ReadyTransition)
        KiDeferredReadyThread(Old);
    else if (Reap)
        KiQueueThreadForReaping(Old);
}

VOID NTAPI KiRundownThread(PKTHREAD Thread)
{
    ULONG_PTR Token;
    if (!Thread || Thread == KeGetCurrentPrcb()->IdleThread || !SchedulerSwitchAllowed() ||
        !NT_SUCCESS(KiAlphaBeginInterruptScope(&Token)))
        SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    (void)KiAlphaPsehRundownThread(Thread);
    if (!NT_SUCCESS(KiAlphaEndInterruptScope(Token)))
        SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
}

BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD Current)
{
    PKPCR Pcr = KeGetPcr();
    PKTHREAD Next = Pcr->Prcb.CurrentThread;
    KIRQL EntryIrql = Pcr->CurrentIrql, OldIrql;
    NTSTATUS Status;
    BOOLEAN Initial;
    while (Next->Running)
        KeMemoryBarrier();
    if (!BeginSchedulerSwitch()) SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    Initial = KiAlphaPsehNeedsInitialFrame(Next);
    {
        NTSTATUS ValStatus = KiAlphaValidateKernelSwitch(Current, Next, TRUE, Initial);
        int PsehOk = 0;
        if (WaitIrql <= DISPATCH_LEVEL && NT_SUCCESS(ValStatus))
            PsehOk = KiAlphaPsehPrepareSchedulerSwitch(Current, Next, Initial, CompleteSwitch);
        if (!PsehOk)
        {
            KiAlphaPrintHexLine("  SW cpu=", (ULONG64)KeGetCurrentProcessorNumber());
            KiAlphaPrintHexLine("  SW val=", (ULONG64)(ULONG)ValStatus);
            KiAlphaPrintHexLine("  SW cur=", (ULONG64)(ULONG_PTR)Current);
            KiAlphaPrintHexLine("  SW nxt=", (ULONG64)(ULONG_PTR)Next);
            KiAlphaPrintHexLine("  SW cstate=", (ULONG64)Current->State);
            KiAlphaPrintHexLine("  SW nstate=", (ULONG64)Next->State);
            KiAlphaPrintHexLine("  SW crun=", (ULONG64)Current->Running);
            KiAlphaPrintHexLine("  SW nrun=", (ULONG64)Next->Running);
            SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
        }
    }
    ++Current->ContextSwitches;
    ++Pcr->Prcb.KeContextSwitches;
    if (Next->ApcState.Process != Current->ApcState.Process &&
        Next->ApcState.Process->DirectoryTableBase != Current->ApcState.Process->DirectoryTableBase)
        KiSwapProcess(Next->ApcState.Process, Current->ApcState.Process);
    KiAlphaSwapKernelStack(Current, Next, Pcr);
    Pcr = KeGetPcr();
    if (KeGetCurrentThread() != Current || Current->State != Running || !Current->Running ||
        !SchedulerSwitchAllowed())
        SchedulerFailure(STATUS_INVALID_DEVICE_STATE);
    Status = KiAlphaChangeLogicalIrql(EntryIrql, EntryIrql >= Pcr->CurrentIrql, &OldIrql);
    if (!NT_SUCCESS(Status)) SchedulerFailure(Status);
    if (Current->ApcState.KernelApcPending)
    {
        if (!Current->SpecialApcDisable && !WaitIrql)
            return TRUE;
        HalRequestSoftwareInterrupt(APC_LEVEL);
    }
    return FALSE;
}
