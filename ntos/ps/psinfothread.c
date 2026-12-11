/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What a caller may ask about a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "pspriv.h"
#define NDEBUG
#include <debug.h>

/*
 * The lengths each class may be asked with, checked before the thread is
 * looked up.
 */
static const PSP_INFORMATION_CLASS PspQueryThreadClasses[MaxThreadInfoClass] =
{
    [ThreadBasicInformation] = PSP_INFO_EXACT(sizeof(THREAD_BASIC_INFORMATION)),
    [ThreadTimes] = PSP_INFO_EXACT(sizeof(KERNEL_USER_TIMES)),
    [ThreadPriority] = PSP_INFO_WRONG_DIRECTION,
    [ThreadBasePriority] = PSP_INFO_WRONG_DIRECTION,
    [ThreadAffinityMask] = PSP_INFO_WRONG_DIRECTION,
    [ThreadImpersonationToken] = PSP_INFO_WRONG_DIRECTION,
    [ThreadDescriptorTableEntry] = PSP_ARCH_DESCRIPTOR_TABLE_ENTRY_CLASS,
    [ThreadEnableAlignmentFaultFixup] = PSP_INFO_WRONG_DIRECTION,
    [ThreadEventPair_Reusable] = PSP_INFO_WRONG_DIRECTION,
    [ThreadQuerySetWin32StartAddress] = PSP_INFO_EXACT(sizeof(PVOID)),
    [ThreadZeroTlsCell] = PSP_INFO_WRONG_DIRECTION,
    [ThreadPerformanceCount] = PSP_INFO_EXACT(sizeof(LARGE_INTEGER)),
    [ThreadAmILastThread] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadIdealProcessor] = PSP_INFO_WRONG_DIRECTION,
    [ThreadPriorityBoost] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadSetTlsArrayAddress] = PSP_INFO_WRONG_DIRECTION,
    [ThreadIsIoPending] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadHideFromDebugger] = PSP_INFO_EXACT_ALIGNED(sizeof(BOOLEAN), sizeof(UCHAR)),
    [ThreadBreakOnTermination] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadSwitchLegacyState] = PSP_INFO_WRONG_DIRECTION,
    [ThreadIsTerminated] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadLastSystemCall] = PSP_INFO_GUARDED(PspInformationAnyLength, 0),
    [ThreadTebInformation] = { PspInformationExactLength, sizeof(ULONG), PSP_INFORMATION_GUARDED_WRITE, sizeof(THREAD_TEB_INFORMATION), 0 },
    [ThreadIoPriority] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadCycleTime] = PSP_INFO_EXACT(sizeof(THREAD_CYCLE_TIME_INFORMATION)),
    [ThreadPagePriority] = PSP_INFO_EXACT(sizeof(PAGE_PRIORITY_INFORMATION)),
    [ThreadActualBasePriority] = PSP_INFO_EXACT(sizeof(LONG)),
    [ThreadCSwitchMon] = PSP_INFO_WRONG_DIRECTION,
    [ThreadCSwitchPmu] = PSP_INFO_WRONG_DIRECTION,
    [ThreadWow64Context] = PSP_INFO_EXACT(sizeof(WOW64_CONTEXT)),
    [ThreadGroupInformation] = PSP_INFO_EXACT(sizeof(GROUP_AFFINITY)),
    [ThreadUmsInformation] = PSP_INFO_WRONG_DIRECTION,
    [ThreadCounterProfiling] = PSP_INFO_EXACT_ALIGNED(sizeof(BOOLEAN), sizeof(UCHAR)),
    [ThreadIdealProcessorEx] = PSP_INFO_EXACT(sizeof(PROCESSOR_NUMBER)),
    [ThreadCpuAccountingInformation] = PSP_INFO_EXACT_ALIGNED(sizeof(BOOLEAN), sizeof(UCHAR)),
    [ThreadSuspendCount] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadHeterogeneousCpuPolicy] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadContainerId] = PSP_INFO_EXACT(sizeof(GUID)),
    [ThreadNameInformation] = PSP_INFO_GUARDED(PspInformationAnyLength, 0),
    [ThreadSelectedCpuSets] = PSP_INFO_MULTIPLE(sizeof(ULONG)),
    [ThreadSystemThreadInformation] = PSP_INFO_EXACT(sizeof(SYSTEM_THREAD_INFORMATION)),
    [ThreadActualGroupAffinity] = PSP_INFO_EXACT(sizeof(GROUP_AFFINITY)),
    [ThreadDynamicCodePolicyInfo] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadExplicitCaseSensitivity] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadWorkOnBehalfTicket] = PSP_INFO_EXACT(sizeof(RTL_WORK_ON_BEHALF_TICKET_EX)),
    [ThreadSubsystemInformation] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadDbgkWerReportActive] = PSP_INFO_WRONG_DIRECTION,
    [ThreadAttachContainer] = PSP_INFO_WRONG_DIRECTION,
    [ThreadManageWritesToExecutableMemory] = PSP_INFO_WRONG_DIRECTION,
    [ThreadPowerThrottlingState] = PSP_INFO_GUARDED(PspInformationAnyLength, 0),
    [ThreadWorkloadClass] = PSP_INFO_WRONG_DIRECTION,
    [ThreadCreateStateChange] = PSP_INFO_WRONG_DIRECTION,
    [ThreadApplyStateChange] = PSP_INFO_WRONG_DIRECTION,
    [ThreadStrongerBadHandleChecks] = PSP_INFO_WRONG_DIRECTION,
    [ThreadEffectiveIoPriority] = PSP_INFO_EXACT(sizeof(ULONG)),
    [ThreadEffectivePagePriority] = PSP_INFO_EXACT(sizeof(ULONG)),
};

/* PRIVATE FUNCTIONS **********************************************************/

static
NTSTATUS
PspReturnThreadInformation(
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_reads_bytes_(DataLength) const VOID *Data,
    _In_ ULONG DataLength,
    _Out_ PULONG ReturnLength)
{
    *ReturnLength = DataLength;

    if (Length < DataLength) return STATUS_INFO_LENGTH_MISMATCH;

    _SEH2_TRY
    {
        RtlCopyMemory(Buffer, Data, DataLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

/*
 * The name a caller gave the thread, as a counted string followed by its own
 * characters. A thread with no name answers with an empty one, which is not
 * the same as failing: having no name is a valid answer. A buffer too small
 * for the name is told how much it needs and is left untouched.
 */
static
NTSTATUS
PspQueryThreadName(
    _In_ PETHREAD Thread,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    PTHREAD_NAME_INFORMATION Out = Buffer;
    PUNICODE_STRING Name;
    PWCHAR Copy = NULL;
    USHORT NameLength = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    /* The name is copied out from under the lock, so a bad buffer cannot fault while it is held */
    PspLockThreadSecurityShared(Thread);

    Name = Thread->ThreadName;
    if (Name != NULL) NameLength = Name->Length;

    *ReturnLength = sizeof(THREAD_NAME_INFORMATION) + NameLength;

    if ((Length >= *ReturnLength) && (NameLength != 0))
    {
        Copy = ExAllocatePoolWithTag(PagedPool, NameLength, TAG_THREAD_NAME);
        if (Copy == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
            RtlCopyMemory(Copy, Name->Buffer, NameLength);
    }

    PspUnlockThreadSecurityShared(Thread);

    if (!NT_SUCCESS(Status)) return Status;
    if (Length < *ReturnLength) return STATUS_BUFFER_TOO_SMALL;

    _SEH2_TRY
    {
        Out->ThreadName.Buffer = (PWCHAR)((PUCHAR)Buffer +
                                          sizeof(THREAD_NAME_INFORMATION));
        Out->ThreadName.Length = NameLength;
        Out->ThreadName.MaximumLength = NameLength;

        if (NameLength != 0)
            RtlCopyMemory(Out->ThreadName.Buffer, Copy, NameLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Copy != NULL) ExFreePoolWithTag(Copy, TAG_THREAD_NAME);

    return Status;
}

/*
 * Everything the system knows about one thread in the shape the system-wide
 * enumeration uses, which is what a caller that already parses that shape
 * asks for when it wants one thread rather than all of them.
 */
static
NTSTATUS
PspQuerySystemThreadInformation(
    _In_ PETHREAD Thread,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    SYSTEM_THREAD_INFORMATION Information;

    PAGED_CODE();

    RtlZeroMemory(&Information, sizeof(Information));

    Information.KernelTime.QuadPart =
        (LONGLONG)Thread->Tcb.KernelTime * KeMaximumIncrement;
    Information.UserTime.QuadPart =
        (LONGLONG)Thread->Tcb.UserTime * KeMaximumIncrement;
    Information.CreateTime = Thread->CreateTime;
    Information.WaitTime = Thread->Tcb.WaitTime;
    Information.StartAddress = Thread->Win32StartAddress;
    Information.ClientId = Thread->Cid;
    Information.Priority = Thread->Tcb.Priority;
    Information.BasePriority = KeQueryBasePriorityThread(&Thread->Tcb);
    Information.ContextSwitches = Thread->Tcb.ContextSwitches;
    Information.ThreadState = Thread->Tcb.State;
    Information.WaitReason = Thread->Tcb.WaitReason;

    return PspReturnThreadInformation(Buffer,
                                      Length,
                                      &Information,
                                      sizeof(Information),
                                      ReturnLength);
}

static
NTSTATUS
PspQueryLastSystemCall(
    _In_ PKTHREAD Thread,
    _Out_ PTHREAD_LAST_SYSCALL_INFORMATION LastCall)
{
    ULONG Attempt;

    RtlZeroMemory(LastCall, sizeof(*LastCall));

    for (Attempt = 0; Attempt < 4; Attempt++)
    {
        UCHAR State = ReadUCharAcquire(&Thread->State);
        ULONG WaitTime = ReadULongAcquire(&Thread->WaitTime);
        ULONG Switches = ReadULongAcquire(&Thread->ContextSwitches);

        if (State == Terminated)
            return STATUS_UNSUCCESSFUL;
        if (State != Waiting)
            return STATUS_INVALID_PARAMETER;

        LastCall->FirstArgument = ReadPointerNoFence(&Thread->FirstArgument);
        LastCall->SystemCallNumber = (USHORT)ReadULongNoFence(&Thread->SystemCallNumber);
        LastCall->WaitTime = (ULONG64)(KeTickCount.LowPart - WaitTime) * KeMaximumIncrement;
        KeMemoryBarrier();

        if ((ReadUCharAcquire(&Thread->State) == State) &&
            (ReadULongAcquire(&Thread->WaitTime) == WaitTime) &&
            (ReadULongAcquire(&Thread->ContextSwitches) == Switches))
        {
            return STATUS_SUCCESS;
        }
    }

    return STATUS_INVALID_PARAMETER;
}

/* SYSTEM CALLS ***************************************************************/

NTSTATUS
NTAPI
NtQueryInformationThread(
    _In_ HANDLE ThreadHandle,
    _In_ THREADINFOCLASS ThreadInformationClass,
    _Out_writes_bytes_(ThreadInformationLength) PVOID ThreadInformation,
    _In_ ULONG ThreadInformationLength,
    _Out_opt_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ACCESS_MASK Access = THREAD_QUERY_INFORMATION;
    THREAD_POWER_THROTTLING_STATE Throttling;
    THREAD_CYCLE_TIME_INFORMATION Cycles;
    THREAD_LAST_SYSCALL_INFORMATION LastCall;
    RTL_WORK_ON_BEHALF_TICKET_EX Ticket;
    THREAD_BASIC_INFORMATION Basic;
    PROCESSOR_NUMBER Processor;
    GROUP_AFFINITY Affinity;
    KERNEL_USER_TIMES Times;
    LARGE_INTEGER Counter;
    WOW64_CONTEXT Wow64;
    ULONG Length = 0;
    PETHREAD Thread;
    NTSTATUS Status;
    PVOID Pointer;
    ULONG Value;
    KIRQL OldIrql;
    GUID Container;

    PAGED_CODE();

    if (ThreadInformationClass >= MaxThreadInfoClass)
        return STATUS_INVALID_INFO_CLASS;

    Status = PspCheckInformationClass(&PspQueryThreadClasses[ThreadInformationClass],
                                      ThreadInformation,
                                      ThreadInformationLength,
                                      NULL,
                                      PreviousMode);
    if (!NT_SUCCESS(Status)) return Status;

    if ((PreviousMode != KernelMode) && (ReturnLength != NULL))
    {
        _SEH2_TRY
        {
            ProbeForWriteUlong(ReturnLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    /* What a thread is, rather than what it is doing, is open more widely */
    if (ThreadInformationClass == ThreadBasicInformation ||
        ThreadInformationClass == ThreadTimes ||
        ThreadInformationClass == ThreadAmILastThread ||
        ThreadInformationClass == ThreadPriorityBoost ||
        ThreadInformationClass == ThreadNameInformation ||
        ThreadInformationClass == ThreadIsTerminated ||
        ThreadInformationClass == ThreadSuspendCount ||
        ThreadInformationClass == ThreadCycleTime ||
        ThreadInformationClass == ThreadSubsystemInformation ||
        ThreadInformationClass == ThreadIdealProcessorEx ||
        ThreadInformationClass == ThreadSelectedCpuSets)
    {
        Access = THREAD_QUERY_LIMITED_INFORMATION;
    }

    /* Reading a thread's registers is reading its state, not its identity */
    if ((ThreadInformationClass == ThreadWow64Context) ||
        (ThreadInformationClass == ThreadLastSystemCall))
    {
        Access = THREAD_GET_CONTEXT;
    }

    Status = ObReferenceObjectByHandle(ThreadHandle,
                                       Access,
                                       PsThreadType,
                                       PreviousMode,
                                       (PVOID*)&Thread,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspProbeInformationForWrite(&PspQueryThreadClasses[ThreadInformationClass],
                                         ThreadInformation,
                                         ThreadInformationLength,
                                         PreviousMode);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Thread);
        return Status;
    }

    switch (ThreadInformationClass)
    {
        case ThreadBasicInformation:
            Basic.ExitStatus = Thread->ExitStatus;
            Basic.TebBaseAddress = Thread->Tcb.Teb;
            Basic.ClientId = Thread->Cid;
            Basic.AffinityMask = KeQueryGroupAffinityThread(&Thread->Tcb, KeQueryPrimaryGroupThread(&Thread->Tcb));
            Basic.Priority = Thread->Tcb.Priority;
            Basic.BasePriority = KeQueryBasePriorityThread(&Thread->Tcb);

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Basic,
                                                sizeof(Basic),
                                                &Length);
            break;

        case ThreadTimes:
            RtlZeroMemory(&Times, sizeof(Times));
            Times.CreateTime = Thread->CreateTime;
            if (Thread->Terminated) Times.ExitTime = Thread->ExitTime;
            Times.KernelTime.QuadPart =
                (LONGLONG)Thread->Tcb.KernelTime * KeMaximumIncrement;
            Times.UserTime.QuadPart =
                (LONGLONG)Thread->Tcb.UserTime * KeMaximumIncrement;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Times,
                                                sizeof(Times),
                                                &Length);
            break;

        case ThreadQuerySetWin32StartAddress:
            Pointer = Thread->Win32StartAddress;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Pointer,
                                                sizeof(Pointer),
                                                &Length);
            break;

        case ThreadPerformanceCount:
            /*
             * A thread keeps no counter of its own; the one the name refers
             * to was never carried past the earliest versions, and nothing
             * reads it, so the answer is nothing.
             */
            Counter.QuadPart = 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Counter,
                                                sizeof(Counter),
                                                &Length);
            break;

        case ThreadAmILastThread:
            Value = (THREAD_TO_PROCESS(Thread)->ActiveThreads == 1) ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadIsIoPending:
            KeAcquireSpinLock(&Thread->IrpListLock, &OldIrql);
            Value = IsListEmpty(&Thread->IrpList) ? 0 : 1;
            KeReleaseSpinLock(&Thread->IrpListLock, OldIrql);

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadIsTerminated:
            Value = Thread->Terminated ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadHideFromDebugger:
            Value = Thread->HideFromDebugger ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(BOOLEAN),
                                                &Length);
            break;

        case ThreadBreakOnTermination:
            Value = Thread->BreakOnTermination ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadPriorityBoost:
            Value = Thread->Tcb.DisableBoost ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            ASSERT(Length == sizeof(ULONG));
            ASSERT(!NT_SUCCESS(Status) || (ThreadInformationLength >= sizeof(ULONG)));
            break;

        case ThreadSuspendCount:
            Value = (ULONG)(UCHAR)Thread->Tcb.SuspendCount;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadCycleTime:
            Cycles.AccumulatedCycles =
                KeQueryTotalCycleTimeThread(&Thread->Tcb,
                                            &Cycles.CurrentCycleCount);

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Cycles,
                                                sizeof(Cycles),
                                                &Length);
            break;

        case ThreadIoPriority:
            Value = Thread->ThreadIoPriority;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadPagePriority:
            Value = Thread->ThreadPagePriority;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadEffectiveIoPriority:
            /*
             * What the thread's requests actually run at: the lower of what
             * the thread asked for and what its process allows, because a
             * thread cannot outrank the process it belongs to.
             */
            Value = Thread->ThreadIoPriority;
            if (THREAD_TO_PROCESS(Thread)->DefaultIoPriority < Value)
                Value = THREAD_TO_PROCESS(Thread)->DefaultIoPriority;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadEffectivePagePriority:
            Value = Thread->ThreadPagePriority;
            if (Value == 0) Value = THREAD_TO_PROCESS(Thread)->DefaultPagePriority;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadActualBasePriority:
            Value = (ULONG)(LONG)Thread->Tcb.BasePriority;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadNameInformation:
            Status = PspQueryThreadName(Thread,
                                        ThreadInformation,
                                        ThreadInformationLength,
                                        &Length);
            break;

        case ThreadIdealProcessorEx:
            RtlZeroMemory(&Processor, sizeof(Processor));
            Processor.Number = (UCHAR)Thread->Tcb.IdealProcessor;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Processor,
                                                sizeof(Processor),
                                                &Length);
            break;

        case ThreadGroupInformation:
        case ThreadActualGroupAffinity:
            /* FIXME: the affinity a thread was given is reported as the one in force, which a system affinity region replaces */
            KeQueryActualGroupAffinityThread(&Thread->Tcb, &Affinity);

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Affinity,
                                                sizeof(Affinity),
                                                &Length);
            break;

        case ThreadHeterogeneousCpuPolicy:
            Value = (ULONG)KeQueryHeteroCpuPolicyThread(&Thread->Tcb, TRUE);

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadContainerId:
            /*
             * The container the thread runs in. Everything here runs in the
             * host, which is named by no identifier at all.
             */
            RtlZeroMemory(&Container, sizeof(Container));

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Container,
                                                sizeof(Container),
                                                &Length);
            break;

        case ThreadSelectedCpuSets:
            Status = PspQueryThreadCpuSets(Thread,
                                           ThreadInformation,
                                           ThreadInformationLength,
                                           &Length);
            break;

        case ThreadSystemThreadInformation:
            Status = PspQuerySystemThreadInformation(Thread,
                                                     ThreadInformation,
                                                     ThreadInformationLength,
                                                     &Length);
            break;

        case ThreadSubsystemInformation:
            Value = THREAD_TO_PROCESS(Thread)->PicoCreated ? SubsystemInformationTypeWSL :
                                                             SubsystemInformationTypeWin32;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadDynamicCodePolicyInfo:
            Value = Thread->DisableDynamicCodeOptOut ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadExplicitCaseSensitivity:
            Value = Thread->ExplicitCaseSensitivity ? 1 : 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(Value),
                                                &Length);
            break;

        case ThreadWorkOnBehalfTicket:
            /*
             * Which other thread's work this one is doing, so that what it
             * costs is charged where the work came from.
             */
            RtlZeroMemory(&Ticket, sizeof(Ticket));

            if (Thread->WorkOnBehalfThread != NULL)
            {
                PETHREAD Behalf = Thread->WorkOnBehalfThread;

                Ticket.Ticket.ThreadId =
                    HandleToUlong(Behalf->Cid.UniqueThread);
                Ticket.Ticket.ThreadCreationTimeLow =
                    (ULONG)Behalf->CreateTime.LowPart;
                Ticket.CurrentThread = (Behalf == Thread) ? 1 : 0;
            }

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Ticket,
                                                sizeof(Ticket),
                                                &Length);
            break;

        case ThreadPowerThrottlingState:
            RtlZeroMemory(&Throttling, sizeof(Throttling));
            if (ThreadInformationLength < sizeof(Throttling.Version))
            {
                Length = sizeof(Throttling);
                Status = STATUS_INFO_LENGTH_MISMATCH;
                break;
            }

            _SEH2_TRY
            {
                if (PreviousMode != KernelMode)
                    ProbeForWrite(ThreadInformation, ThreadInformationLength, sizeof(ULONG));
                Throttling.Version = ((PTHREAD_POWER_THROTTLING_STATE)ThreadInformation)->Version;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (NT_SUCCESS(Status) && (Throttling.Version != 1))
                Status = STATUS_INVALID_PARAMETER;
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Thread);
                return Status;
            }

            if (ThreadInformationLength != sizeof(Throttling))
            {
                Length = sizeof(Throttling);
                Status = STATUS_INFO_LENGTH_MISMATCH;
                break;
            }

            Throttling.ControlMask = Thread->PowerThrottlingControlMask;
            Throttling.StateMask = Thread->PowerThrottlingStateMask;
            _SEH2_TRY
            {
                RtlCopyMemory(ThreadInformation, &Throttling, sizeof(Throttling));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Thread);
                return Status;
            }
            Length = sizeof(Throttling);
            break;

        case ThreadWow64Context:
            /*
             * The 32-bit state of a thread that runs 32-bit code. A thread
             * that runs none has no such state to report.
             */
            if (THREAD_TO_PROCESS(Thread)->WoW64Process == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            if (ThreadInformationLength != sizeof(WOW64_CONTEXT))
            {
                Length = sizeof(WOW64_CONTEXT);
                Status = STATUS_INFO_LENGTH_MISMATCH;
                break;
            }

            RtlZeroMemory(&Wow64, sizeof(Wow64));

            if (PreviousMode != KernelMode)
            {
                _SEH2_TRY
                {
                    Wow64.ContextFlags =
                        ((PWOW64_CONTEXT)ThreadInformation)->ContextFlags;
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    Status = _SEH2_GetExceptionCode();
                }
                _SEH2_END;

                if (!NT_SUCCESS(Status)) break;
            }
            else
            {
                Wow64.ContextFlags =
                    ((PWOW64_CONTEXT)ThreadInformation)->ContextFlags;
            }

            Status = PspArchCopyLiveWow64Context(Thread, &Wow64, FALSE);
            if (Status == STATUS_NOT_FOUND)
            {
                Status = PspCopyWow64CpuAreaContext(Thread, &Wow64, FALSE);
                if (NT_SUCCESS(Status))
                    Status = PspArchCopyWow64DebugRegisters(Thread, &Wow64, FALSE);
            }
            if (NT_SUCCESS(Status))
            {
                Status = PspReturnThreadInformation(ThreadInformation,
                                                    ThreadInformationLength,
                                                    &Wow64,
                                                    sizeof(Wow64),
                                                    &Length);
            }
            break;

        case ThreadCounterProfiling:
        case ThreadCpuAccountingInformation:
            /* Neither the thread's counters nor its time are kept for anyone else */
            Value = 0;

            Status = PspReturnThreadInformation(ThreadInformation,
                                                ThreadInformationLength,
                                                &Value,
                                                sizeof(BOOLEAN),
                                                &Length);
            break;

        case ThreadLastSystemCall:
            if ((ThreadInformationLength != sizeof(THREAD_LAST_SYSCALL_INFORMATION)) &&
                (ThreadInformationLength != FIELD_OFFSET(THREAD_LAST_SYSCALL_INFORMATION, WaitTime)))
            {
                ObDereferenceObject(Thread);
                return STATUS_INFO_LENGTH_MISMATCH;
            }

            Status = PspQueryLastSystemCall(&Thread->Tcb, &LastCall);
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Thread);
                return Status;
            }

            _SEH2_TRY
            {
                PTHREAD_LAST_SYSCALL_INFORMATION Out = ThreadInformation;

                if (PreviousMode != KernelMode)
                    ProbeForWrite(Out, ThreadInformationLength, sizeof(ULONG));
                Out->FirstArgument = LastCall.FirstArgument;
                Out->SystemCallNumber = LastCall.SystemCallNumber;
                if (ThreadInformationLength == sizeof(THREAD_LAST_SYSCALL_INFORMATION))
                    Out->WaitTime = LastCall.WaitTime;
                Length = ThreadInformationLength;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            break;

        case ThreadTebInformation:
        {
            THREAD_TEB_INFORMATION Request;
            SIZE_T Copied = 0;

            ASSERT(ThreadInformationLength == sizeof(Request));
            _SEH2_TRY
            {
                if (PreviousMode != KernelMode)
                    ProbeForRead(ThreadInformation, sizeof(Request), sizeof(ULONG));
                Request = *(PTHREAD_TEB_INFORMATION)ThreadInformation;
                if (PreviousMode != KernelMode)
                    ProbeForWrite(Request.TebInformation, Request.BytesToRead, sizeof(UCHAR));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (NT_SUCCESS(Status) &&
                ((Request.BytesToRead == 0) ||
                 (Request.TebOffset >= sizeof(TEB)) ||
                 (Request.BytesToRead > sizeof(TEB) - Request.TebOffset) ||
                 (Thread->Tcb.Teb == NULL)))
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            if (NT_SUCCESS(Status))
            {
                Status = MmCopyVirtualMemory(PsGetThreadProcess(Thread),
                                             (PUCHAR)Thread->Tcb.Teb + Request.TebOffset,
                                             PsGetCurrentProcess(),
                                             Request.TebInformation,
                                             Request.BytesToRead,
                                             PreviousMode,
                                             &Copied);
            }
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Thread);
                return Status;
            }
            ASSERT(Copied == Request.BytesToRead);
            Length = Request.BytesToRead;
            break;
        }

        case ThreadDescriptorTableEntry:
            Status = PspArchQueryDescriptorThread(Thread,
                                                  ThreadInformation,
                                                  ThreadInformationLength,
                                                  &Length);
            /* A selector without an entry leaves the caller's length alone */
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Thread);
                return Status;
            }
            ASSERT(Length == sizeof(LDT_ENTRY));
            break;

        /*
         * The classes below are written and never read.
         */
        case ThreadPriority:
        case ThreadBasePriority:
        case ThreadAffinityMask:
        case ThreadImpersonationToken:
        case ThreadEnableAlignmentFaultFixup:
        case ThreadZeroTlsCell:
        case ThreadIdealProcessor:
        case ThreadSetTlsArrayAddress:
        case ThreadSwitchLegacyState:
        case ThreadAttachContainer:
        case ThreadManageWritesToExecutableMemory:
        case ThreadWorkloadClass:
        case ThreadStrongerBadHandleChecks:
            Status = STATUS_INVALID_INFO_CLASS;
            break;

        default:
            Status = STATUS_INVALID_INFO_CLASS;
            break;
    }

    ObDereferenceObject(Thread);

    if (ReturnLength == NULL) return Status;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *ReturnLength = Length;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            /* The answer was written; only the length could not be */
        }
        _SEH2_END;
    }
    else
    {
        *ReturnLength = Length;
    }

    return Status;
}
