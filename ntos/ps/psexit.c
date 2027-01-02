/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ending a thread and a process, and taking apart what is left
 *              once the last thread is gone
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/psw32.h>
#include "pspriv.h"
#ifdef KDBG
#include "../kdbg/kdbbreak.h"
#endif
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

LIST_ENTRY PspReaperListHead;
WORK_QUEUE_ITEM PspReaperWorkItem;
BOOLEAN PspReaping;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Whether the process has begun to go away. A caller that sees this is told
 * the process is terminating rather than being allowed to act on it.
 */
BOOLEAN
NTAPI
PspIsProcessExiting(
    _In_ PEPROCESS Process)
{
    return (BOOLEAN)(Process->ProcessExiting || Process->ProcessDelete);
}

/*
 * A process or thread marked to break on termination is one the system was
 * told it cannot do without, so the debugger is given the chance to look at
 * it before anything else happens.
 */
VOID
NTAPI
PspCatchCriticalBreak(
    _In_ PCSTR Message,
    _In_ PVOID Object,
    _In_ BOOLEAN IsThread,
    _In_ PCSTR ImageName,
    _In_ NTSTATUS ExitStatus)
{
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, Message, Object, ImageName, ExitStatus);

    if (!KdDebuggerEnabled || KdDebuggerNotPresent)
    {
        KeBugCheckEx(CRITICAL_PROCESS_DIED,
                     (ULONG_PTR)Object,
                     IsThread,
                     0,
                     0);
    }

    DbgBreakPoint();
}

/*
 * Tells the ports a caller registered that the thread is on its way out, and
 * gives up what was kept for each.
 */
static
VOID
PspSendTerminationMessages(
    _In_ PETHREAD Thread)
{
    PTERMINATION_PORT Port;
    PTERMINATION_PORT Next;
    CLIENT_DIED_MSG Message;

    PAGED_CODE();

    Port = Thread->TerminationPort;
    Thread->TerminationPort = NULL;

    while (Port != NULL)
    {
        Next = Port->Next;

        RtlZeroMemory(&Message, sizeof(Message));
        Message.h.u1.s1.TotalLength = sizeof(Message);
        Message.h.u1.s1.DataLength = sizeof(Message.CreateTime);
        Message.h.u2.s2.Type = LPC_CLIENT_DIED;
        Message.CreateTime = Thread->CreateTime;
        LpcRequestPort(Port->Port, &Message.h);

        ObDereferenceObject(Port->Port);
        ExFreePoolWithTag(Port, TAG_TERMINATE_APC);

        Port = Next;
    }
}

/*
 * Tells the port a process registered for its exceptions that its last thread
 * is leaving, which is how a subsystem learns that a process it was told
 * about has gone, even one whose threads never ran.
 */
static
VOID
PspNotifyExceptionPortOfExit(
    _In_ PETHREAD Thread,
    _In_ PEPROCESS Process)
{
    CLIENT_DIED_MSG Message;

    PAGED_CODE();

    if (Process->ExceptionPortData == NULL) return;

    RtlZeroMemory(&Message, sizeof(Message));
    Message.h.u1.s1.TotalLength = sizeof(Message);
    Message.h.u1.s1.DataLength = sizeof(Message.CreateTime);
    Message.h.u2.s2.Type = LPC_CLIENT_DIED;
    Message.CreateTime = Thread->CreateTime;
    LpcRequestPort(Process->ExceptionPortData, &Message.h);
}

/*
 * An APC that was queued but never delivered is dropped here. A
 * thread on its way out will not run one, and whoever queued it has no claim
 * on the memory the control block sits in.
 */
static
VOID
PspDrainApcs(
    _In_ PETHREAD Thread,
    _In_ KPROCESSOR_MODE Mode)
{
    PLIST_ENTRY First;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    /* A timer still set by the thread could queue its APC again while the ring below is walked */
    ASSERT(IsListEmpty(&Thread->ActiveTimerListHead));

    First = KeFlushQueueApc(&Thread->Tcb, Mode);
    if (First == NULL) return;

    /* What comes back is the list with its head taken out, so it is a ring */
    Entry = First;
    do
    {
        PKAPC Apc = CONTAINING_RECORD(Entry, KAPC, ApcListEntry);

        Entry = Entry->Flink;

        if (Apc->RundownRoutine != NULL) Apc->RundownRoutine(Apc);
        else if (Mode == UserMode) ExFreePool(Apc);
    } while (Entry != First);
}

/* PUBLIC FUNCTIONS ***********************************************************/

static
VOID
PspDeleteKernelStack(
    _Inout_ PETHREAD Thread)
{
    KiDeleteCalloutStacks(&Thread->Tcb);
    MmDeleteKernelStack(Thread->Tcb.StackBase, (BOOLEAN)Thread->Tcb.LargeStack);
    KeUninitThread(&Thread->Tcb);
}

/*
 * The work item that finishes with a thread the scheduler left behind. A
 * thread cannot free the stack it is standing on, so the last of it is done
 * here, on another thread's stack.
 */
VOID
NTAPI
PspReapRoutine(
    _In_ PVOID Context)
{
    PETHREAD Thread;

    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    /*
     * The whole chain is taken at once, which also leaves the head empty so
     * that the next thread to be reaped queues this work item again. The chain
     * holds the threads themselves, each naming the next in its reaper link.
     */
    Thread = (PETHREAD)InterlockedExchangePointer((PVOID*)&PspReaperListHead.Flink,
                                                  NULL);

    while (Thread != NULL)
    {
        PETHREAD Next = Thread->ReaperLink;

        PspDeleteKernelStack(Thread);
        ObDereferenceObject(Thread);

        Thread = Next;
    }
}

static
VOID
PspReleaseUserStack(
    _In_ PTEB Teb)
{
    PVOID Stack = NULL, Stack32 = NULL;
    SIZE_T Size = 0;
    TEB32 *Teb32;

    PAGED_CODE();

    _SEH2_TRY
    {
        if (Teb->ReservedPad1) Stack = Teb->DeallocationStack;
        if (Teb->WowTebOffset != 0)
        {
            Teb32 = (TEB32 *)((PUCHAR)Teb + Teb->WowTebOffset);
            if (Teb32->ReservedPad1) Stack32 = UlongToPtr(Teb32->DeallocationStack);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Stack = NULL;
        Stack32 = NULL;
    }
    _SEH2_END;

    if (Stack != NULL) ZwFreeVirtualMemory(NtCurrentProcess(), &Stack, &Size, MEM_RELEASE);
    Size = 0;
    if (Stack32 != NULL) ZwFreeVirtualMemory(NtCurrentProcess(), &Stack32, &Size, MEM_RELEASE);
}

/*
 * Everything a thread does on its own way out, running on the thread itself.
 * It never returns: the scheduler takes the thread away at the end.
 */
VOID
NTAPI
PspExitThread(
    _In_ NTSTATUS ExitStatus)
{
    PETHREAD Thread = PsGetCurrentThread();
    PEPROCESS Process = THREAD_TO_PROCESS(Thread);
    W32_PROCESS_CALLOUT ProcessParameters;
    W32_THREAD_CALLOUT ThreadParameters;
    BOOLEAN LastThread;
    LONG ActiveThreads;
    PTEB Teb;

    PAGED_CODE();

    InterlockedCompareExchange((PLONG)&Thread->ExitStatus, ExitStatus, STATUS_PENDING);

    /* A suspension still on its way in would stop the thread for good, because nobody ends it a second time */
    KeEnterCriticalRegion();
    PspSetCrossThreadFlag(Thread, CT_TERMINATED_BIT);
    while (KeResumeThread(&Thread->Tcb) != 0);
    KeLeaveCriticalRegion();

    if (Thread->BreakOnTermination)
    {
        PspCatchCriticalBreak("Terminating critical thread 0x%p (in %s), exit status 0x%08lx\n",
                              Thread,
                              TRUE,
                              (PCSTR)Process->ImageFileName,
                              ExitStatus);
    }

    KeQuerySystemTime(&Thread->ExitTime);

    /*
     * Nothing may be looking the thread up by identifier from here on, and
     * the wait is what makes sure nobody still is.
     */
    ExWaitForRundownProtectionRelease(&Thread->RundownProtect);

    IoCancelThreadIo(Thread);
    ExTimerRundown();
    CmpFlushNotifyThread(Thread);
    PspDrainApcs(Thread, UserMode);
    PspSendTerminationMessages(Thread);
    LpcExitThread(Thread);
    DbgkCloseThreadDebugObject(Thread);

    PspRunCreateThreadNotifyRoutines(Thread, FALSE);

    if (Thread->PicoNotifyExit) PspPicoThreadExit(Thread);

    /* The windowing kernel takes its per-thread state down while the thread can still run */
    if (Thread->Tcb.Win32Thread != NULL)
    {
        RtlZeroMemory(&ThreadParameters, sizeof(ThreadParameters));
        ThreadParameters.Thread = Thread;
        ThreadParameters.Event = W32_THREAD_ENDING;
        (VOID)PsInvokeWin32Callout(W32CalloutThread, &ThreadParameters);
    }

    KeRundownThread();

    PspTlsThreadCleanup(Thread);
    PspRundownPropertySet(&Thread->PropertySet);
    PopReleaseThreadPowerObject(Thread->LegacyPowerObject);
    Thread->LegacyPowerObject = NULL;
    PopRemoveShutdownWait(Thread);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Process->ProcessLock);

    ActiveThreads = InterlockedDecrement((PLONG)&Process->ActiveThreads);
    ASSERT(ActiveThreads >= 0);
    LastThread = (ActiveThreads == 0);
    Process->LastThreadExitStatus = ExitStatus;

    if (LastThread)
    {
        PspSetProcessFlag(Process, PSF_PROCESS_EXITING_BIT);
        if (Process->ExitStatus == STATUS_PENDING)
            Process->ExitStatus = ExitStatus;
    }

    ExReleasePushLockExclusive(&Process->ProcessLock);
    KeLeaveCriticalRegion();

    if (!LastThread && !Thread->HideFromDebugger) DbgkExitThread(ExitStatus);

    if (LastThread) PspNotifyExceptionPortOfExit(Thread, Process);

    /*
     * The process is finished with before the thread leaves its own list,
     * because what the process does on its way out needs its address space
     * and this is the last thread that can still reach it.
     */
    /* Its per-process state goes before the handles and the address space it refers to */
    if (LastThread && (Process->Win32Process != NULL))
    {
        RtlZeroMemory(&ProcessParameters, sizeof(ProcessParameters));
        ProcessParameters.Process = Process;
        (VOID)PsInvokeWin32Callout(W32CalloutProcess, &ProcessParameters);
    }

    if (LastThread) PspExitProcess(TRUE, Process);

    PspDeleteThreadSecurity(Thread);

    Teb = Thread->Tcb.Teb;
    if (Teb != NULL)
    {
        /* The last thread's stack and TEB went with the address space PspExitProcess cleaned */
        /* A thread the process exit ended keeps them for the DLL_PROCESS_DETACH code that still reaches them */
        if (!LastThread && !Process->ProcessExiting)
        {
            PspReleaseUserStack(Teb);
            MmDeleteTeb(Process, Teb);
        }
        Thread->Tcb.Teb = NULL;
    }

    PspRunLegoRoutine(&Thread->Tcb);

#ifdef _M_ARM64
    KiChpeReleaseDeferredApcs(&Thread->Tcb);
#endif

    KeDisableThreadApcQueueing(&Thread->Tcb);

    ASSERT(Thread->Tcb.CombinedApcDisable == 0);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!IsListEmpty(&Thread->Tcb.ApcState.ApcListHead[KernelMode])) KiCheckForKernelApcDelivery();
    PspDrainApcs(Thread, KernelMode);
    PspDrainApcs(Thread, UserMode);

    /* The scheduler does not come back to a terminated thread */
    KeTerminateThread(0);
}

/*
 * What the process does once its last thread is leaving. The handle table
 * goes first, because closing a handle can need the address space.
 */
VOID
NTAPI
PspExitProcess(
    _In_ BOOLEAN LastThread,
    _In_ PEPROCESS Process)
{
    PVOID Section;

    PAGED_CODE();

    PspSetProcessFlag(Process, PSF_PROCESS_EXITING_BIT);
    KeQuerySystemTime(&Process->ExitTime);

    if (!LastThread) return;

    if (Process->BreakOnTermination)
    {
        PspCatchCriticalBreak("Terminating critical process 0x%p (%s), exit status 0x%08lx\n",
                              Process,
                              FALSE,
                              (PCSTR)Process->ImageFileName,
                              Process->ExitStatus);
    }

    if (Process->PicoCreated) PspPicoProcessExit(Process);

    if (Process->CreateReported)
    {
        PspClearProcessFlag(Process, PSF_CREATE_REPORTED_BIT);
        PspSetProcessFlag2(Process, PSF2_EXIT_PROCESS_REPORTED_BIT);
        PspRunCreateProcessNotifyRoutines(Process, NULL);
    }

    ObKillProcess(Process);
    ExpWnfExitProcess(Process);

    if (Process->DebugPort != NULL) DbgkExitProcess(Process->ExitStatus);

#ifdef KDBG
    KdbProcessExit(Process);
#endif
    MmCleanProcessAddressSpace(Process);

    /* With no view of it left the process lets go of its image, so whoever waited for it may replace the file */
    Section = InterlockedExchangePointer(&Process->SectionObject, NULL);
    if (Section != NULL) ObDereferenceObject(Section);

    PspExitProcessFromJob(Process);

    ExReleaseProcessTimerResolution(Process);

    /* Nothing of the process runs any more, so it takes no new thread and cannot be ended again */
    PspSetProcessFlag(Process, PSF_PROCESS_DELETE_BIT);

    /* Waiters on the process wake once its handles and address space are gone */
    KeSetProcess(&Process->Pcb, 0, FALSE);
}

/*
 * The kernel APC a thread runs when somebody else asked it to end. It may be
 * in the middle of kernel-mode work, so it only queues the user APC that ends
 * the thread on its way back to user mode.
 */
VOID
NTAPI
PsExitSpecialApc(
    _In_ PKAPC Apc,
    _Inout_ PKNORMAL_ROUTINE *NormalRoutine,
    _Inout_ PVOID *NormalContext,
    _Inout_ PVOID *SystemArgument1,
    _Inout_ PVOID *SystemArgument2)
{
    PVOID ExitStatus = *NormalContext;

    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    PAGED_CODE();

    /* TODO: Windows' stage for ending a system thread from another thread is unknown; it ends in the kernel normal routine */
    if (PsIsSystemThread(PsGetCurrentThread()))
        return;

    *NormalRoutine = NULL;

    KeAlertThread(KeGetCurrentThread(), UserMode);
    KeInitializeApc(Apc,
                    KeGetCurrentThread(),
                    OriginalApcEnvironment,
                    KiSchedulerApcTerminate,
                    PspExitApcRundown,
                    PspExitNormalApc,
                    UserMode,
                    ExitStatus);

    if (!KeInsertQueueApc(Apc, Apc, NULL, 2))
        ExFreePoolWithTag(Apc, TAG_PS_APC);
}

VOID
NTAPI
PspExitNormalApc(
    _In_ PVOID NormalContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(SystemArgument2);

    PAGED_CODE();

    ExFreePoolWithTag(SystemArgument1, TAG_PS_APC);
    /* A thread already on its way out, for one it began itself, does not start again */
    if (InterlockedCompareExchange((PLONG)&PsGetCurrentThread()->ExitStatus,
                                   (LONG)(ULONG_PTR)NormalContext,
                                   STATUS_PENDING) != STATUS_PENDING)
    {
        return;
    }
    PspExitThread((NTSTATUS)(ULONG_PTR)NormalContext);
}

/*
 * An exit APC that was queued but never ran leaves the control block behind,
 * and this is where it is given back.
 */
VOID
NTAPI
PspExitApcRundown(
    _In_ PKAPC Apc)
{
    PAGED_CODE();

    ExFreePoolWithTag(Apc, TAG_PS_APC);
}

/*
 * Ends a thread named by pointer. A thread ends itself on the spot; another
 * thread is ended by an APC it runs for itself, because only the thread can
 * take itself apart.
 */
NTSTATUS
NTAPI
PspTerminateThreadByPointer(
    _In_ PETHREAD Thread,
    _In_ NTSTATUS ExitStatus,
    _In_ BOOLEAN bSelf)
{
    PKAPC Apc;
    BOOLEAN Queued = FALSE;

    PAGED_CODE();

    if (bSelf && Thread == PsGetCurrentThread())
    {
        PspExitThread(ExitStatus);
        return STATUS_SUCCESS;
    }

    if (PspThreadTerminationCommitted(Thread))
        return STATUS_SUCCESS;

    Apc = ExAllocatePoolWithTag(NonPagedPool, sizeof(KAPC), TAG_PS_APC);
    if (Apc == NULL)
        return PspThreadTerminationCommitted(Thread) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeApc(Apc,
                    &Thread->Tcb,
                    OriginalApcEnvironment,
                    PsExitSpecialApc,
                    PspExitApcRundown,
                    PspExitNormalApc,
                    KernelMode,
                    (PVOID)(ULONG_PTR)ExitStatus);

    /* A terminator stopped before it released the thread would leave a suspended one that nobody else can end */
    /* Publish the flag and queue the APC before releasing concurrent suspend checks. */
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Thread->ThreadLock);
    if (!(PspSetCrossThreadFlag(Thread, CT_TERMINATED_BIT) & CT_TERMINATED_BIT))
        Queued = KeInsertQueueApc(Apc, Apc, NULL, 2);
    ExReleasePushLockExclusive(&Thread->ThreadLock);

    if (!Queued)
    {
        KeLeaveCriticalRegion();
        ExFreePoolWithTag(Apc, TAG_PS_APC);
        return STATUS_SUCCESS;
    }

    /* An alertable wait, in either mode, ends with STATUS_ALERTED when the thread is told to end */
    /* Woken only once the APC is queued: a thread that sees it is ending must not get back to user mode first */
    KeAlertThread(&Thread->Tcb, KernelMode);

    IoCancelThreadOpens(Thread);

    /*
     * A thread waiting in user mode has to be woken for the APC to run, and
     * one that never started has to be let go.
     */
    if (Thread->Tcb.State == Terminated)
    {
        KeLeaveCriticalRegion();
        return STATUS_SUCCESS;
    }

    /* An alertable wait in kernel mode ends with STATUS_ALERTED so the thread reaches its exit */
    KeAlertThread(&Thread->Tcb, KernelMode);
    ASSERT(Thread->Terminated);
    KeForceResumeThread(&Thread->Tcb);
    KeLeaveCriticalRegion();
    return STATUS_SUCCESS;
}

/*
 * Ends every thread of a process. The process is marked as going first, so
 * no new thread can be made into it while its threads are being ended.
 */
static
NTSTATUS
PspTerminateProcessThreads(
    _In_ PEPROCESS Process,
    _In_ NTSTATUS ExitStatus,
    _In_ BOOLEAN EndCaller)
{
    PETHREAD Thread;
    PETHREAD Self = PsGetCurrentThread();
    NTSTATUS Status = STATUS_NOTHING_TO_TERMINATE;
    BOOLEAN WasExiting;

    PAGED_CODE();

    if (Process->BreakOnTermination)
    {
        PspCatchCriticalBreak("Terminating critical process 0x%p (%s), exit status 0x%08lx\n",
                              Process,
                              FALSE,
                              (PCSTR)Process->ImageFileName,
                              ExitStatus);
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Process->ProcessLock);
    /* A process that never had a thread has no exit to report */
    if (Process->ExitStatus == STATUS_PENDING && (!IsListEmpty(&Process->ThreadListHead) || Process->PicoCreated))
        Process->ExitStatus = ExitStatus;
    WasExiting = (BOOLEAN)Process->ProcessExiting;
    PspSetProcessFlag(Process, PSF_PROCESS_EXITING_BIT);
    ExReleasePushLockExclusive(&Process->ProcessLock);
    KeLeaveCriticalRegion();

    Thread = PsGetNextProcessThread(Process, NULL);
    while (Thread != NULL)
    {
        /*
         * A thread that asks for its own process to end finishes the walk
         * first and only then ends itself, so the other threads are told.
         */
        if (Thread != Self)
        {
            PspTerminateThreadByPointer(Thread, ExitStatus, FALSE);
        }

        Status = STATUS_SUCCESS;
        Thread = PsGetNextProcessThread(Process, Thread);
    }

    /* No last thread will tell the provider that a pico process with none has ended */
    if (Status == STATUS_NOTHING_TO_TERMINATE && !WasExiting && Process->PicoCreated)
        PspPicoProcessExit(Process);

    /* With no last thread to run its exit, the process gives up its handles and is signalled here */
    if (Status == STATUS_NOTHING_TO_TERMINATE && !WasExiting)
    {
        ObClearProcessHandleTable(Process);
        KeSetProcess(&Process->Pcb, 0, FALSE);
    }

    if (EndCaller && THREAD_TO_PROCESS(Self) == Process)
    {
        PspTerminateThreadByPointer(Self, ExitStatus, TRUE);
    }

    return Status;
}

NTSTATUS
NTAPI
PspTerminateProcess(
    _In_ PEPROCESS Process,
    _In_ NTSTATUS ExitStatus)
{
    return PspTerminateProcessThreads(Process, ExitStatus, TRUE);
}

NTSTATUS
NTAPI
PsTerminateProcess(
    _In_ PEPROCESS Process,
    _In_ NTSTATUS ExitStatus)
{
    return PspTerminateProcess(Process, ExitStatus);
}

/*
 * Ends the kernel thread that calls it. A thread that is not a system thread
 * has a user-mode side that would be left behind, so it is refused.
 */
NTSTATUS
NTAPI
PsTerminateSystemThread(
    _In_ NTSTATUS ExitStatus)
{
    PETHREAD Thread = PsGetCurrentThread();

    PAGED_CODE();

    if (!Thread->SystemThread) return STATUS_INVALID_PARAMETER;

    return PspTerminateThreadByPointer(Thread, ExitStatus, TRUE);
}

/*
 * The last of a thread object, once nothing names it any more. A thread that
 * never ran is taken apart here instead of by the reaper.
 */
VOID
NTAPI
PspDeleteThread(
    _In_ PVOID ObjectBody)
{
    PETHREAD Thread = ObjectBody;
    PEPROCESS Process = (PEPROCESS)Thread->Tcb.ApcState.Process;

    PAGED_CODE();

    if (Thread->Cid.UniqueThread != NULL)
    {
        PspRemoveCid(Thread->Cid.UniqueThread);
        Thread->Cid.UniqueThread = NULL;
    }

    PspDeleteThreadSecurity(Thread);

    if (Thread->ThreadName != NULL)
    {
        ExFreePoolWithTag(Thread->ThreadName, TAG_THREAD_NAME);
        Thread->ThreadName = NULL;
    }

    /* A thread that ran had its stack freed by the reaper */
    if (Thread->Tcb.InitialStack != NULL) PspDeleteKernelStack(Thread);

    if (Process != NULL)
    {
        /* A thread stays on its process's list until here, so a walker holding it can still step past it */
        if (Thread->ThreadInserted)
        {
            KeEnterCriticalRegion();
            ExAcquirePushLockExclusive(&Process->ProcessLock);
            RemoveEntryList(&Thread->ThreadListEntry);
            PspClearCrossThreadFlag(Thread, CT_THREAD_INSERTED_BIT);
            ExReleasePushLockExclusive(&Process->ProcessLock);
            KeLeaveCriticalRegion();
        }

        Thread->Tcb.ApcState.Process = NULL;
        ObDereferenceObject(Process);
    }
}

/*
 * The last of a process object. By now it has no threads, so its address
 * space and everything it held are given back.
 */
VOID
NTAPI
PspDeleteProcess(
    _In_ PVOID ObjectBody)
{
    PEPROCESS Process = ObjectBody;

    PAGED_CODE();

    PspSetProcessFlag(Process, PSF_PROCESS_DELETE_BIT);

    /* FIXME: a process deleted without ever having had a thread keeps the handles it inherited open */

    /* A process deleted without having exited leaves its jobs while it still has its identifier */
    PspRemoveProcessFromJob(Process);

    if (Process->UniqueProcessId != NULL)
    {
        PspRemoveCid(Process->UniqueProcessId);
        Process->UniqueProcessId = NULL;
    }

    if (Process->ProcessInserted)
    {
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&PspActiveProcessLock);
        RemoveEntryList(&Process->ActiveProcessLinks);
        ExReleasePushLockExclusive(&PspActiveProcessLock);
        KeLeaveCriticalRegion();
        PspClearProcessFlag(Process, PSF_PROCESS_INSERTED_BIT);
    }

    PspDeleteProcessSecurity(Process);
    ObDereferenceDeviceMap(Process);

    if (Process->DebugPort != NULL)
    {
        ObDereferenceObject(Process->DebugPort);
        Process->DebugPort = NULL;
    }

    if (Process->ExceptionPortData != NULL)
    {
        ObDereferenceObject(Process->ExceptionPortData);
        Process->ExceptionPortData = NULL;
    }

    if (Process->SectionObject != NULL)
    {
        ObDereferenceObject(Process->SectionObject);
        Process->SectionObject = NULL;
    }

    if (Process->ImageFilePointer != NULL)
    {
        ObDereferenceObject(Process->ImageFilePointer);
        Process->ImageFilePointer = NULL;
    }

    if (Process->SeAuditProcessCreationInfo.ImageFileName != NULL)
    {
        ExFreePoolWithTag(Process->SeAuditProcessCreationInfo.ImageFileName,
                          TAG_SEPA);
        Process->SeAuditProcessCreationInfo.ImageFileName = NULL;
    }

    if (Process->WorkingSetWatch != NULL)
    {
        ExFreePoolWithTag(Process->WorkingSetWatch, TAG_PS_WS_WATCH);
        Process->WorkingSetWatch = NULL;
    }

    if (Process->DiskCounters != NULL)
    {
        ExFreePoolWithTag(Process->DiskCounters, TAG_PS_ENERGY);
        Process->DiskCounters = NULL;
    }

    if (Process->EnergyContext != NULL)
    {
        ExFreePoolWithTag(Process->EnergyContext, TAG_PS_ENERGY);
        Process->EnergyContext = NULL;
    }

    if (Process->WoW64Process != NULL)
    {
        ExFreePoolWithTag(Process->WoW64Process, TAG_WOW64_PROCESS);
        Process->WoW64Process = NULL;
    }

    /* TODO: on x86 the process's LDT and its DOS-machine objects are no
     * longer torn down here; that belongs in an architecture hook */
    if (Process->HasAddressSpace)
    {
        MmDeleteProcessAddressSpace(Process);
        PspClearProcessFlag(Process, PSF_HAS_ADDRESS_SPACE_BIT);
    }

    KeUninitializeProcess(&Process->Pcb);

    PspReturnQuotasOnDestroy(Process);
    PspDereferenceQuotaBlock(Process, Process->QuotaBlock);
}

/*
 * Keeps a process from finishing its exit while a caller looks at it. What
 * the caller is promised is that the process's address space and handle
 * table are still there until the matching release.
 */
NTSTATUS
NTAPI
PsAcquireProcessExitSynchronization(
    _In_ PEPROCESS Process)
{
    PAGED_CODE();

    if (!ExAcquireRundownProtection(&Process->RundownProtect))
        return STATUS_PROCESS_IS_TERMINATING;

    return STATUS_SUCCESS;
}

VOID
NTAPI
PsReleaseProcessExitSynchronization(
    _In_ PEPROCESS Process)
{
    PAGED_CODE();

    ExReleaseRundownProtection(&Process->RundownProtect);
}

/*
 * Walks the processes and names each one that is still there. Only the
 * debugger asks for this, when it wants to know what is left running.
 */
VOID
NTAPI
PspDumpThreads(
    _In_ BOOLEAN IncludeSystem)
{
    PEPROCESS Process;

    Process = PsGetNextProcess(NULL);
    while (Process != NULL)
    {
        PETHREAD Thread = PsGetNextProcessThread(Process, NULL);

        while (Thread != NULL)
        {
            if (IncludeSystem || !Thread->SystemThread)
            {
                DbgPrint("%-16s PID %-6Iu TID %-6Iu THREAD %p state %u\n",
                         Process->ImageFileName,
                         (ULONG_PTR)Process->UniqueProcessId,
                         (ULONG_PTR)Thread->Cid.UniqueThread,
                         Thread,
                         Thread->Tcb.State);
            }

            Thread = PsGetNextProcessThread(Process, Thread);
        }

        Process = PsGetNextProcess(Process);
    }
}

/*
 * Shutdown. Every process but the one doing the shutting down is ended, so
 * that nothing is still running when the system stops.
 */
VOID
NTAPI
PspShutdownProcessManager(VOID)
{
    PEPROCESS Self = PsGetCurrentProcess();
    PEPROCESS Process;

    PAGED_CODE();

    Process = PsGetNextProcess(NULL);
    while (Process != NULL)
    {
        if (Process != Self && Process != PsInitialSystemProcess)
            PspTerminateProcess(Process, STATUS_SYSTEM_SHUTDOWN);

        Process = PsGetNextProcess(Process);
    }

    ApphelpCacheShutdown();
}

/* SYSTEM CALLS ***************************************************************/

/*
 * Ends a process. A caller that names no process ends its own, and a caller
 * that names its own process is told so after the other threads are gone,
 * because its own thread does not come back from here.
 */
NTSTATUS
NTAPI
NtTerminateProcess(
    _In_opt_ HANDLE ProcessHandle,
    _In_ NTSTATUS ExitStatus)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PEPROCESS Process;
    BOOLEAN EndCaller;
    NTSTATUS Status;

    PAGED_CODE();

    if (ProcessHandle == NULL)
    {
        Process = PsGetCurrentProcess();
        ObReferenceObject(Process);
    }
    else
    {
        Status = ObReferenceObjectByHandle(ProcessHandle,
                                           PROCESS_TERMINATE,
                                           PsProcessType,
                                           PreviousMode,
                                           (PVOID*)&Process,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;
    }

    /*
     * A process that is already going away cannot be told to go away again;
     * the caller is told that is what is happening.
     */
    if (Process->ProcessDelete)
    {
        ObDereferenceObject(Process);
        return STATUS_PROCESS_IS_TERMINATING;
    }

    /* No handle ends every other thread of the caller's process and leaves the caller running */
    EndCaller = (ProcessHandle != NULL) && (Process == THREAD_TO_PROCESS(PsGetCurrentThread()));
    Status = PspTerminateProcessThreads(Process, ExitStatus, FALSE);
    ObDereferenceObject(Process);

    /* The caller does not come back, so it ends only once this call holds nothing */
    if (EndCaller) PspTerminateThreadByPointer(PsGetCurrentThread(), ExitStatus, TRUE);

    return Status;
}

/*
 * Ends a thread. A caller that names no thread ends its own. Ending the only
 * thread of a process ends the process with it, because a process without a
 * thread cannot run.
 */
NTSTATUS
NTAPI
NtTerminateThread(
    _In_opt_ HANDLE ThreadHandle,
    _In_ NTSTATUS ExitStatus)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETHREAD Self = PsGetCurrentThread();
    PETHREAD Thread;
    NTSTATUS Status;

    PAGED_CODE();

    if (ThreadHandle == NULL)
    {
        Thread = Self;
        ObReferenceObject(Thread);
    }
    else
    {
        Status = ObReferenceObjectByHandle(ThreadHandle,
                                           THREAD_TERMINATE,
                                           PsThreadType,
                                           PreviousMode,
                                           (PVOID*)&Thread,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;
    }

    /* A thread outside the kernel may not be ended by a user-mode caller */
    if (Thread->SystemThread && PreviousMode != KernelMode)
    {
        ObDereferenceObject(Thread);
        return STATUS_INVALID_HANDLE;
    }

    /* A thread ending itself does not come back, so it lets go of the object first: running keeps it alive */
    if (Thread == Self)
    {
        ObDereferenceObject(Thread);
        return PspTerminateThreadByPointer(Thread, ExitStatus, TRUE);
    }

    /* Ending a thread that already ended succeeds and keeps its first exit status */
    Status = PspTerminateThreadByPointer(Thread, ExitStatus, FALSE);
    ObDereferenceObject(Thread);
    return Status;
}

/*
 * Asks to be told, on a port, when the calling thread ends. The port is kept
 * until then, and more than one may be registered.
 */
NTSTATUS
NTAPI
NtRegisterThreadTerminatePort(
    _In_ HANDLE PortHandle)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETHREAD Thread = PsGetCurrentThread();
    PTERMINATION_PORT Entry;
    PVOID Port;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(PortHandle,
                                       0,
                                       LpcPortObjectType,
                                       PreviousMode,
                                       &Port,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), TAG_TERMINATE_APC);
    if (Entry == NULL)
    {
        ObDereferenceObject(Port);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Entry->Port = Port;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Thread->ThreadLock);
    Entry->Next = Thread->TerminationPort;
    Thread->TerminationPort = Entry;
    ExReleasePushLockExclusive(&Thread->ThreadLock);
    KeLeaveCriticalRegion();

    return STATUS_SUCCESS;
}
