/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Making a thread, starting it, opening one, and what a thread
 *              answers about itself
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "pspriv.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Puts the thread on its process's list and gives it an identifier. A process
 * that is already exiting takes no new thread, which is what keeps a thread
 * from being created into a process on its way out.
 */
static
NTSTATUS
PspInsertThread(
    _In_ PETHREAD Thread,
    _In_ PEPROCESS Process,
    _In_ BOOLEAN FirstThread)
{

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Process->ProcessLock);

    if (Process->ProcessDelete ||
        (!FirstThread && Process->ProcessExiting))
    {
        ExReleasePushLockExclusive(&Process->ProcessLock);
        KeLeaveCriticalRegion();
        PspRemoveCid(Thread->Cid.UniqueThread);
        Thread->Cid.UniqueThread = NULL;
        return STATUS_PROCESS_IS_TERMINATING;
    }

    InsertTailList(&Process->ThreadListHead, &Thread->ThreadListEntry);
    PspSetCrossThreadFlag(Thread, CT_THREAD_INSERTED_BIT);

    if (InterlockedIncrement((PLONG)&Process->ActiveThreads) >
        (LONG)Process->ActiveThreadsHighWatermark)
    {
        Process->ActiveThreadsHighWatermark = Process->ActiveThreads;
    }

    ExReleasePushLockExclusive(&Process->ProcessLock);
    KeLeaveCriticalRegion();

    return STATUS_SUCCESS;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * A system thread that lets an exception reach the top of its stack has
 * nothing left to run, and the fault is in the kernel, so the system stops
 * here rather than carrying on with a thread in an unknown state.
 */
LONG
NTAPI
PspUnhandledExceptionInSystemThread(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                 Pointers->ExceptionRecord->ExceptionCode,
                 (ULONG_PTR)Pointers->ExceptionRecord->ExceptionAddress,
                 (ULONG_PTR)Pointers->ExceptionRecord,
                 (ULONG_PTR)Pointers->ContextRecord);

    return EXCEPTION_EXECUTE_HANDLER;
}

/*
 * Where a kernel thread begins. The routine it was given is called, and a
 * routine that returns instead of ending the thread ends it here, because
 * there is nowhere for a kernel thread to return to.
 */
VOID
NTAPI
PspSystemThreadStartup(
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_ PVOID StartContext)
{
    PETHREAD Thread = PsGetCurrentThread();

    /*
     * The dispatcher hands a thread its first turn with the processor still
     * raised; what the thread runs expects to own it, so it is lowered here.
     */
    KeLowerIrql(PASSIVE_LEVEL);

    /* A thread killed before it ever ran must not call anything */
    if (!Thread->Terminated)
    {
        _SEH2_TRY
        {
            StartRoutine(StartContext);
        }
        _SEH2_EXCEPT(PspUnhandledExceptionInSystemThread(
                         _SEH2_GetExceptionInformation()))
        {
            /* The filter stops the system, so nothing runs here */
        }
        _SEH2_END;
    }

    PspTerminateThreadByPointer(Thread, STATUS_SUCCESS, TRUE);
}

/*
 * Where a user thread begins, on the kernel side. The create notifications
 * and the debugger are told the thread exists, and the trap frame the thread
 * returns through is pointed at user mode.
 */
VOID
NTAPI
PspUserThreadStartup(
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_ PVOID StartContext)
{
    PETHREAD Thread = PsGetCurrentThread();
    PEPROCESS Process = THREAD_TO_PROCESS(Thread);

    KeEnterCriticalRegion();

    /* As for a system thread: the processor is the new thread's from here */
    KeLowerIrql(PASSIVE_LEVEL);

    UNREFERENCED_PARAMETER(StartRoutine);
    UNREFERENCED_PARAMETER(StartContext);

    ASSERT(Process->CreateReported);

    /*
     * The creator has told the plain routines. The rest run on the new thread, in
     * its own process, which lets a driver touch its user address space.
     */
    PspRunCreateThreadNotifyRoutines(Thread, TRUE);

    if (!Thread->HideFromDebugger)
        DbgkCreateThread(Thread, Thread->Win32StartAddress);

    KeLeaveCriticalRegion();

    /* A thread ended through an APC leaves on its way to user mode, with the status it was given */
    if (Thread->Terminated && !Thread->Tcb.ApcState.UserApcPending)
    {
        PspTerminateThreadByPointer(Thread, STATUS_SUCCESS, TRUE);
        return;
    }

    if (Thread->Tcb.Header.Minimal)
    {
        PspPicoThreadStartup(KeGetTrapFrame(&Thread->Tcb),
                             KeGetExceptionFrame(&Thread->Tcb));
        return;
    }

    /* A new thread's first return to user mode goes through the frames made for it below its stack */
    PspArchInitializeUserThreadStartup(KeGetExceptionFrame(&Thread->Tcb),
                                       KeGetTrapFrame(&Thread->Tcb));
}

/*
 * Tells the drivers that watch processes and threads about a new thread, on
 * the thread that made it and before the new one can run. The first thread of
 * a process stands for the process, and a driver may refuse that one.
 */
static
NTSTATUS
PspReportThreadCreation(
    _In_ PEPROCESS Process,
    _In_ PETHREAD Thread,
    _In_opt_ PCPSP_PROCESS_SOURCE Source)
{
    PS_CREATE_NOTIFY_INFO Info;
    PFILE_OBJECT FileObject = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Thread != PsGetCurrentThread());
    ASSERT(Thread->Tcb.State == Initialized);

    KeEnterCriticalRegion();

    if ((PspSetProcessFlag(Process, PSF_CREATE_REPORTED_BIT) & PSF_CREATE_REPORTED_BIT) == 0 &&
        PspProcessNotifyRoutineCount != 0)
    {
        PsReferenceProcessFilePointer(Process, &FileObject);

        RtlZeroMemory(&Info, sizeof(Info));
        Info.Size = sizeof(Info);
        Info.IsSubsystemProcess = Process->PicoCreated;
        Info.ParentProcessId = Process->InheritedFromUniqueProcessId;
        Info.CreatingThreadId = PsGetCurrentThread()->Cid;
        Info.FileObject = FileObject;
        Info.CreationStatus = STATUS_SUCCESS;
        if (Source != NULL)
        {
            ASSERT(Source->ImageFileName != NULL);
            Info.FileOpenNameAvailable = TRUE;
            Info.ImageFileName = Source->ImageFileName;
            Info.CommandLine = Source->CommandLine;
        }
        else if (FileObject != NULL)
        {
            Info.ImageFileName = &FileObject->FileName;
        }

        PspRunCreateProcessNotifyRoutines(Process, &Info);
        if (!NT_SUCCESS(Info.CreationStatus))
            Status = Info.CreationStatus;

        if (FileObject != NULL)
            ObDereferenceObject(FileObject);
    }

    PspRunCreateThreadNotifyRoutines(Thread, TRUE);

    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
PspStartTerminatedThread(
    _In_ PETHREAD Thread)
{
    PspSetCrossThreadFlag(Thread, CT_TERMINATED_BIT);
    KeStartThread(&Thread->Tcb);
    KeForceResumeThread(&Thread->Tcb);
    KeReadyThread(&Thread->Tcb);
}

/*
 * The whole of making a thread. A user thread needs a stack and a block of
 * its own in user memory; a kernel thread needs neither.
 */
NTSTATUS
NTAPI
PspCreateThread(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE ProcessHandle,
    _In_opt_ PEPROCESS TargetProcess,
    _Out_opt_ PCLIENT_ID ClientId,
    _In_opt_ PCONTEXT ThreadContext,
    _In_opt_ PINITIAL_TEB InitialTeb,
    _In_opt_ PINITIAL_TEB Wow64InitialTeb,
    _In_ ULONG CreateFlags,
    _In_opt_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext,
    _In_opt_ PVOID Win32StartAddress,
    _In_opt_ PCPSP_PROCESS_SOURCE ProcessSource)
{
    /* A thread given a routine is the kernel's own, whoever the calling thread last served */
    KPROCESSOR_MODE PreviousMode = (StartRoutine != NULL) ? KernelMode
                                                          : ExGetPreviousMode();
    BOOLEAN FirstThread = FALSE;
    PEPROCESS Process = NULL;
    PETHREAD Thread = NULL;
    PVOID KernelStack = NULL;
    PTEB Teb = NULL;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    /*
     * A kernel thread is given a routine to run; a user thread is given the
     * state to start in. Neither one may be asked for both or for neither.
     */
    if ((StartRoutine == NULL) == (ThreadContext == NULL))
        return STATUS_INVALID_PARAMETER_MIX;

    if (TargetProcess != NULL)
    {
        Process = TargetProcess;
        ObReferenceObject(Process);
    }
    else
    {
        Status = ObReferenceObjectByHandle(ProcessHandle,
                                           PROCESS_CREATE_THREAD,
                                           PsProcessType,
                                           PreviousMode,
                                           (PVOID*)&Process,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;
    }

    Status = ObCreateObject(PreviousMode,
                            PsThreadType,
                            ObjectAttributes,
                            PreviousMode,
                            NULL,
                            sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION,
                            0,
                            0,
                            (PVOID*)&Thread);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Process);
        return Status;
    }

    RtlZeroMemory(Thread, sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION);
    KiAttachThreadAffinity(&Thread->Tcb,
                           (PKI_THREAD_AFFINITY)((PUCHAR)(Thread + 1)));

    InitializeListHead(&Thread->IrpList);
    InitializeListHead(&Thread->ActiveTimerListHead);
    InitializeListHead(&Thread->BoostList);
    InitializeListHead(&Thread->DeboostList);
    InitializeListHead(&Thread->AlpcWaitListEntry);
    InitializeListHead(&Thread->OwnerEntryListHead);
    InitializeListHead(&Thread->DisownedOwnerEntryListHead);
    KeInitializeSemaphore(&Thread->AlpcWaitSemaphore, 0, 1);
    KeInitializeSpinLock(&Thread->ActiveTimerListLock);
    ExInitializePushLock(&Thread->ThreadLock);
    ExInitializeRundownProtection(&Thread->RundownProtect);
    KeQuerySystemTime(&Thread->CreateTime);
    Thread->Cid.UniqueProcess = Process->UniqueProcessId;
    Thread->ReadClusterSize = MmReadClusterSize;
    PspSetThreadIoPriority(Thread, IoPriorityNormal);
    PspSetThreadPagePriority(Thread, Process->DefaultPagePriority);
    Thread->ExitStatus = STATUS_PENDING;

    /* The identifier is part of the thread's user block, so it exists first */
    Status = PspInsertCid(Thread, &Thread->Cid.UniqueThread);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Thread);
        ObDereferenceObject(Process);
        return Status;
    }

    if (StartRoutine != NULL) PspSetCrossThreadFlag(Thread, CT_SYSTEM_THREAD_BIT);
    if ((CreateFlags & THREAD_CREATE_FLAGS_HIDE_FROM_DEBUGGER) != 0)
        PspSetCrossThreadFlag(Thread, CT_HIDE_FROM_DEBUGGER_BIT);
    if ((ThreadContext != NULL) && Process->PicoCreated) PspSetCrossThreadFlag(Thread, CT_PICO_NOTIFY_EXIT_BIT);

    KernelStack = MmCreateKernelStack(FALSE, 0);
    if (KernelStack == NULL)
    {
        ObDereferenceObject(Thread);
        ObDereferenceObject(Process);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /*
     * A user thread needs its block in user memory before it is initialized,
     * because the block is part of the state the thread starts in.
     */
    if (ThreadContext != NULL)
    {
        Status = Process->PicoCreated ? STATUS_SUCCESS :
                                        MmCreateTeb(Process,
                                                    &Thread->Cid,
                                                    InitialTeb,
                                                    Wow64InitialTeb,
                                                    &Teb);
        if (!NT_SUCCESS(Status))
        {
            MmDeleteKernelStack(KernelStack, FALSE);
            ObDereferenceObject(Thread);
            ObDereferenceObject(Process);
            return Status;
        }

        Thread->Win32StartAddress = Win32StartAddress;
    }
    else
    {
        Thread->StartAddress = (PVOID)StartRoutine;
    }

    Status = KeInitThread(&Thread->Tcb,
                          KernelStack,
                          (ThreadContext != NULL) ? PspUserThreadStartup
                                                  : PspSystemThreadStartup,
                          StartRoutine,
                          StartContext,
                          ThreadContext,
                          Teb,
                          &Process->Pcb);
    if (!NT_SUCCESS(Status))
    {
        if (Teb != NULL) MmDeleteTeb(Process, Teb);
        MmDeleteKernelStack(KernelStack, FALSE);
        ObDereferenceObject(Thread);
        ObDereferenceObject(Process);
        return Status;
    }

    if (Thread->PicoNotifyExit) Thread->Tcb.Header.Minimal = TRUE;

    /*
     * From here the thread names its process, so it keeps a reference of its
     * own on it: a process never goes away under a thread of its own. That
     * reference is given back when the thread object is deleted.
     */
    ObReferenceObject(Process);

    /*
     * Whoever brings the active thread count up from nothing is the first
     * thread, and only the first thread may enter a process that is new.
     */
    FirstThread = ((CreateFlags & THREAD_CREATE_FLAGS_INITIAL_THREAD) != 0 ||
                   Process->ActiveThreads == 0);

    Status = PspInsertThread(Thread, Process, FirstThread);
    if (!NT_SUCCESS(Status))
    {
        if (Teb != NULL) MmDeleteTeb(Process, Teb);
        ObDereferenceObject(Thread);
        ObDereferenceObject(Process);
        return Status;
    }

    /*
     * A thread the caller wants suspended is suspended before it can run, so
     * it never executes an instruction the caller did not allow.
     */
    if ((CreateFlags & THREAD_CREATE_FLAGS_CREATE_SUSPENDED) != 0)
    {
        /* A creator stopped halfway would leave a thread that was told to end suspended */
        KeEnterCriticalRegion();
        KeSuspendThread(&Thread->Tcb);

        /* The process may have been ended since the thread went on its list, and that end released the thread only once */
        if (PspThreadTerminationCommitted(Thread)) KeForceResumeThread(&Thread->Tcb);
        KeLeaveCriticalRegion();
    }

    /*
     * This reference is what keeps the thread object alive while the thread
     * runs. It is handed to whoever reaps the thread, so it is never given
     * back here, on either outcome.
     */
    ObReferenceObject(Thread);

    Status = ObInsertObject(Thread,
                            NULL,
                            DesiredAccess,
                            0,
                            NULL,
                            &Handle);
    if (!NT_SUCCESS(Status))
    {
        /*
         * The thread is already on its process's list and an identifier for
         * it is already handed out, so it has to be killed rather than
         * dropped: it is started only to run its own termination.
         */
        PspStartTerminatedThread(Thread);
        ObDereferenceObject(Process);
        return Status;
    }

    PspLabelWithPrimaryToken(Thread, Process);

    Status = PspReportThreadCreation(Process, Thread, ProcessSource);
    if (!NT_SUCCESS(Status))
    {
        /* The process is told to end before its thread starts, so the thread runs only its own termination */
        ObCloseHandle(Handle, KernelMode);
        KeStartThread(&Thread->Tcb);
        PspTerminateProcess(Process, Status);
        KeReadyThread(&Thread->Tcb);
        ObDereferenceObject(Process);
        return Status;
    }

    if (ClientId != NULL)
    {
        if (PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                *ClientId = Thread->Cid;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        else
        {
            *ClientId = Thread->Cid;
        }
    }

    if (NT_SUCCESS(Status) && ThreadHandle != NULL)
    {
        if (PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                *ThreadHandle = Handle;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        else
        {
            *ThreadHandle = Handle;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Handle, KernelMode);
        PspStartTerminatedThread(Thread);
        ObDereferenceObject(Process);
        return Status;
    }

    /* From here the thread runs, so nothing of it may be touched again */
    KeStartThread(&Thread->Tcb);
    KeReadyThread(&Thread->Tcb);

    ObDereferenceObject(Process);
    return Status;
}

/*
 * Makes a thread that runs in the kernel. A caller that names no process
 * gets a thread of the system process.
 */
NTSTATUS
NTAPI
PsCreateSystemThread(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE ProcessHandle,
    _Out_opt_ PCLIENT_ID ClientId,
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext)
{
    PEPROCESS Target = NULL;

    PAGED_CODE();

    if (ProcessHandle == NULL) Target = PsInitialSystemProcess;

    return PspCreateThread(ThreadHandle,
                           DesiredAccess,
                           ObjectAttributes,
                           ProcessHandle,
                           Target,
                           ClientId,
                           NULL,
                           NULL,
                           NULL,
                           0,
                           StartRoutine,
                           StartContext,
                           NULL,
                           NULL);
}

NTSTATUS
NTAPI
PsCreateSystemThreadEx(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE ProcessHandle,
    _Out_opt_ PCLIENT_ID ClientId,
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext,
    _In_opt_ PGROUP_AFFINITY GroupAffinity,
    _In_opt_ PULONG IdealProcessor)
{
    PROCESSOR_NUMBER Ideal, Previous;
    PETHREAD Thread;
    NTSTATUS Status;

    PAGED_CODE();

    if (GroupAffinity != NULL &&
        (GroupAffinity->Mask == 0 ||
         GroupAffinity->Group >= KeQueryActiveGroupCount() ||
         (GroupAffinity->Mask & ~KeQueryGroupAffinity(GroupAffinity->Group)) != 0))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (IdealProcessor != NULL && !NT_SUCCESS(KeGetProcessorNumberFromIndex(*IdealProcessor, &Ideal)))
        return STATUS_INVALID_PARAMETER;

    if (GroupAffinity == NULL && IdealProcessor == NULL)
    {
        return PsCreateSystemThread(ThreadHandle,
                                    DesiredAccess,
                                    ObjectAttributes,
                                    ProcessHandle,
                                    ClientId,
                                    StartRoutine,
                                    StartContext);
    }

    /* The thread is held until it is placed, so it never runs anywhere else first */
    Status = PspCreateThread(ThreadHandle,
                             DesiredAccess,
                             ObjectAttributes,
                             ProcessHandle,
                             (ProcessHandle == NULL) ? PsInitialSystemProcess : NULL,
                             ClientId,
                             NULL,
                             NULL,
                             NULL,
                             THREAD_CREATE_FLAGS_CREATE_SUSPENDED,
                             StartRoutine,
                             StartContext,
                             NULL,
                             NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(*ThreadHandle,
                                       0,
                                       PsThreadType,
                                       KernelMode,
                                       (PVOID *)&Thread,
                                       NULL);
    ASSERT(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
        return Status;

    if (GroupAffinity != NULL)
        KeSetGroupAffinityThread(&Thread->Tcb, GroupAffinity->Group, GroupAffinity->Mask);
    if (IdealProcessor != NULL)
        KeSetIdealProcessorThreadEx(&Thread->Tcb, &Ideal, &Previous);

    PsResumeThread(Thread, NULL);
    ObDereferenceObject(Thread);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PspOpenThreadTarget(
    _In_ HANDLE ProcessHandle,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Outptr_ PEPROCESS *Process,
    _Out_ PHANDLE TargetHandle)
{
    PEPROCESS Target;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(ProcessHandle,
                                       PROCESS_CREATE_THREAD,
                                       PsProcessType,
                                       PreviousMode,
                                       (PVOID*)&Target,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObOpenObjectByPointer(Target,
                                   OBJ_KERNEL_HANDLE,
                                   NULL,
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE,
                                   PsProcessType,
                                   KernelMode,
                                   TargetHandle);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Target);
        return Status;
    }

    *Process = Target;
    return STATUS_SUCCESS;
}

#ifdef _WIN64
/* A 32-bit context names a WoW64 thread: it is the thread's 32-bit state, on the stack the caller made, and the native side gets its own */
static
NTSTATUS
PspCreateWow64ThreadFromContext(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ProcessHandle,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PCLIENT_ID ClientId,
    _In_ ULONG Eip,
    _In_ ULONG Eax,
    _In_ ULONG Ebx,
    _In_ ULONG Esp,
    _In_ PINITIAL_TEB Wow64InitialTeb,
    _In_ ULONG CreateFlags)
{
    INITIAL_TEB InitialTeb;
    HANDLE TargetHandle;
    PEPROCESS Process;
    CONTEXT Context;
    SIZE_T Size = 0;
    NTSTATUS Status;

    Status = PspOpenThreadTarget(ProcessHandle, PreviousMode, &Process, &TargetHandle);
    if (!NT_SUCCESS(Status)) return Status;

    if (Process->WoW64Process == NULL)
        Status = STATUS_INVALID_PARAMETER;
    else
        Status = PspAllocateUserStack(TargetHandle, 0, PSP_DEFAULT_STACK_RESERVE, PAGE_SIZE, 0, &InitialTeb);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(TargetHandle, KernelMode);
        ObDereferenceObject(Process);
        return Status;
    }

    Status = PspCreateWow64CpuArea(TargetHandle, &InitialTeb, Eip, Eax, Ebx, Esp);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Context, sizeof(Context));
        PsArchInitializeUserThreadContext(&Context,
                                          PspRtlUserThreadStart,
                                          (PVOID)(ULONG_PTR)Eax,
                                          (PVOID)(ULONG_PTR)Ebx,
                                          InitialTeb.StackBase);

        Status = PspCreateThread(ThreadHandle,
                                 DesiredAccess,
                                 ObjectAttributes,
                                 NULL,
                                 Process,
                                 ClientId,
                                 &Context,
                                 &InitialTeb,
                                 Wow64InitialTeb,
                                 CreateFlags,
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL);
    }

    if (!NT_SUCCESS(Status))
        ZwFreeVirtualMemory(TargetHandle, &InitialTeb.AllocatedStackBase, &Size, MEM_RELEASE);

    ObCloseHandle(TargetHandle, KernelMode);
    ObDereferenceObject(Process);
    return Status;
}
#endif

/* SYSTEM CALLS ***************************************************************/

NTSTATUS
NTAPI
NtCreateThread(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ProcessHandle,
    _Out_ PCLIENT_ID ClientId,
    _In_ PCONTEXT ThreadContext,
    _In_ PINITIAL_TEB InitialTeb,
    _In_ BOOLEAN CreateSuspended)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    INITIAL_TEB SafeInitialTeb;
    CONTEXT SafeContext;
    ULONG CreateFlags = 0;
#ifdef _WIN64
    ULONG Eip, Eax, Ebx, Esp;
#endif

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(ThreadHandle);
            ProbeForWrite(ClientId, sizeof(CLIENT_ID), sizeof(ULONG));
            ProbeForRead(ThreadContext, sizeof(CONTEXT), sizeof(ULONG));
            ProbeForRead(InitialTeb, sizeof(INITIAL_TEB), sizeof(ULONG));
            SafeContext = *ThreadContext;
            SafeInitialTeb = *InitialTeb;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        SafeContext = *ThreadContext;
        SafeInitialTeb = *InitialTeb;
    }

    /* Only a growable stack may be named: the fixed-stack form is gone */
    if ((SafeInitialTeb.PreviousStackBase != NULL) ||
        (SafeInitialTeb.PreviousStackLimit != NULL))
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (CreateSuspended) CreateFlags |= THREAD_CREATE_FLAGS_CREATE_SUSPENDED;

#ifdef _WIN64
    if (PsArchGetWow64StartContext(&SafeContext, &Eip, &Eax, &Ebx, &Esp))
        return PspCreateWow64ThreadFromContext(ThreadHandle,
                                               DesiredAccess,
                                               ObjectAttributes,
                                               ProcessHandle,
                                               PreviousMode,
                                               ClientId,
                                               Eip,
                                               Eax,
                                               Ebx,
                                               Esp,
                                               &SafeInitialTeb,
                                               CreateFlags);
#endif

    return PspCreateThread(ThreadHandle,
                           DesiredAccess,
                           ObjectAttributes,
                           ProcessHandle,
                           NULL,
                           ClientId,
                           &SafeContext,
                           &SafeInitialTeb,
                           NULL,
                           CreateFlags,
                           NULL,
                           NULL,
                           PsArchGetUserThreadStartRoutine(&SafeContext),
                           NULL);
}

#ifdef _WIN64
/* A thread a WoW64 process is given at a 32-bit entry starts on its own 32-bit stack at the 32-bit RtlUserThreadStart */
static
NTSTATUS
PspCreateWow64ThreadState(
    _In_ PEPROCESS Process,
    _In_ HANDLE TargetHandle,
    _In_ PVOID StartRoutine,
    _In_opt_ PVOID Argument,
    _In_ SIZE_T Reserve,
    _In_ SIZE_T Commit,
    _Inout_ PINITIAL_TEB InitialTeb,
    _Out_ PINITIAL_TEB Wow64InitialTeb,
    _Out_ PBOOLEAN Wow64Thread)
{
    ULONG ThreadStart;
    NTSTATUS Status;

    *Wow64Thread = FALSE;
    if ((ULONG_PTR)StartRoutine > MAXULONG || Process->WoW64Process == NULL) return STATUS_SUCCESS;

    Status = PsGetWow64SystemDll(Process, NULL, &ThreadStart);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspAllocateUserStack(TargetHandle, MAXLONG, Reserve, Commit, MM_WOW64_STACK_GUARD_PAGES * PAGE_SIZE, Wow64InitialTeb);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspCreateWow64CpuArea(TargetHandle,
                                   InitialTeb,
                                   ThreadStart,
                                   PtrToUlong(StartRoutine),
                                   PtrToUlong(Argument),
                                   PtrToUlong(Wow64InitialTeb->StackBase) - 3 * sizeof(ULONG));
    if (!NT_SUCCESS(Status))
    {
        SIZE_T Size = 0;

        ZwFreeVirtualMemory(TargetHandle, &Wow64InitialTeb->AllocatedStackBase, &Size, MEM_RELEASE);
        return Status;
    }

    *Wow64Thread = TRUE;
    return STATUS_SUCCESS;
}
#endif

/* The stack the kernel made for a thread is the kernel's to free, however the thread ends */
static
NTSTATUS
PspMarkKernelMadeStack(
    _In_ PETHREAD Thread,
    _In_ BOOLEAN Wow64Thread)
{
    PTEB Teb = Thread->Tcb.Teb;
    NTSTATUS Status = STATUS_SUCCESS;
    KAPC_STATE ApcState;

    PAGED_CODE();

    /* A Pico process has no thread blocks */
    if (Teb == NULL) return STATUS_SUCCESS;

    KeStackAttachProcess(&THREAD_TO_PROCESS(Thread)->Pcb, &ApcState);
    _SEH2_TRY
    {
        Teb->ReservedPad1 = TRUE;
        if (Wow64Thread) ((TEB32 *)((PUCHAR)Teb + Teb->WowTebOffset))->ReservedPad1 = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    KeUnstackDetachProcess(&ApcState);
    return Status;
}

static
NTSTATUS
PspCreateThreadOnNewStack(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ PEPROCESS Process,
    _In_ HANDLE TargetHandle,
    _Out_opt_ PCLIENT_ID ClientId,
    _In_ PVOID StartRoutine,
    _In_opt_ PVOID Argument,
    _In_ ULONG CreateFlags,
    _In_ SIZE_T ZeroBits,
    _In_ SIZE_T Reserve,
    _In_ SIZE_T Commit,
    _Out_ PBOOLEAN Wow64Thread)
{
    INITIAL_TEB InitialTeb;
    INITIAL_TEB Wow64InitialTeb;
    CONTEXT Context;
    NTSTATUS Status;

    PAGED_CODE();

    *Wow64Thread = FALSE;
    Status = PspAllocateUserStack(TargetHandle,
                                  ZeroBits,
                                  Reserve,
                                  Commit,
                                  0,
                                  &InitialTeb);
    if (!NT_SUCCESS(Status)) return Status;

#ifdef _WIN64
    Status = PspCreateWow64ThreadState(Process,
                                       TargetHandle,
                                       StartRoutine,
                                       Argument,
                                       Reserve,
                                       Commit,
                                       &InitialTeb,
                                       &Wow64InitialTeb,
                                       Wow64Thread);
    if (!NT_SUCCESS(Status))
    {
        SIZE_T Size = 0;

        ZwFreeVirtualMemory(TargetHandle, &InitialTeb.AllocatedStackBase, &Size, MEM_RELEASE);
        return Status;
    }
#endif

    RtlZeroMemory(&Context, sizeof(Context));
    PsArchInitializeUserThreadContext(&Context,
                                      PspRtlUserThreadStart,
                                      StartRoutine,
                                      Argument,
                                      InitialTeb.StackBase);

    Status = PspCreateThread(ThreadHandle,
                             DesiredAccess,
                             ObjectAttributes,
                             NULL,
                             Process,
                             ClientId,
                             &Context,
                             &InitialTeb,
                             *Wow64Thread ? &Wow64InitialTeb : NULL,
                             CreateFlags,
                             NULL,
                             NULL,
                             StartRoutine,
                             NULL);
    if (!NT_SUCCESS(Status))
    {
        SIZE_T Size = 0;

        ZwFreeVirtualMemory(TargetHandle,
                            &InitialTeb.AllocatedStackBase,
                            &Size,
                            MEM_RELEASE);
        if (*Wow64Thread)
        {
            Size = 0;
            ZwFreeVirtualMemory(TargetHandle, &Wow64InitialTeb.AllocatedStackBase, &Size, MEM_RELEASE);
        }
    }

    return Status;
}

/*
 * The newer form, which builds the state the thread starts in from the entry
 * point the caller names and allocates the stack itself.
 */
NTSTATUS
NTAPI
NtCreateThreadEx(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ProcessHandle,
    _In_ PVOID StartRoutine,
    _In_opt_ PVOID Argument,
    _In_ ULONG CreateFlags,
    _In_ SIZE_T ZeroBits,
    _In_ SIZE_T StackSize,
    _In_ SIZE_T MaximumStackSize,
    _In_opt_ PPS_ATTRIBUTE_LIST AttributeList)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PSP_CREATE_ATTRIBUTES Attributes;
    BOOLEAN Wow64Thread;
    HANDLE TargetHandle;
    HANDLE Handle = NULL;
    CLIENT_ID ClientId;
    PEPROCESS Process;
    PETHREAD Thread;
    NTSTATUS Status;

    PAGED_CODE();

    if ((CreateFlags & ~PSP_CREATE_THREAD_FLAGS) != 0) return STATUS_INVALID_PARAMETER_7;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(ThreadHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = PspCaptureAttributes(AttributeList, PreviousMode, &Attributes);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspOpenThreadTarget(ProcessHandle, PreviousMode, &Process, &TargetHandle);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspCreateThreadOnNewStack(&Handle,
                                       DesiredAccess,
                                       ObjectAttributes,
                                       Process,
                                       TargetHandle,
                                       &ClientId,
                                       StartRoutine,
                                       Argument,
                                       CreateFlags | THREAD_CREATE_FLAGS_CREATE_SUSPENDED,
                                       ZeroBits,
                                       MaximumStackSize,
                                       StackSize,
                                       &Wow64Thread);
    ObCloseHandle(TargetHandle, KernelMode);
    ObDereferenceObject(Process);
    if (!NT_SUCCESS(Status)) return Status;

    /*
     * Where the thread runs, who owns its stack and where its own block
     * landed are settled before it runs for the first time.
     */
    Status = ObReferenceObjectByHandle(Handle,
                                       0,
                                       PsThreadType,
                                       KernelMode,
                                       (PVOID*)&Thread,
                                       NULL);
    if (NT_SUCCESS(Status))
    {
        PVOID Teb = Thread->Tcb.Teb;

        Status = PspMarkKernelMadeStack(Thread, Wow64Thread);
        if (NT_SUCCESS(Status)) Status = PspApplyThreadAttributes(Thread, &Attributes);

        if (NT_SUCCESS(Status) && PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                if (Attributes.ClientId != NULL) *Attributes.ClientId = ClientId;
                if (Attributes.TebAddress != NULL) *Attributes.TebAddress = Teb;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        else if (NT_SUCCESS(Status))
        {
            if (Attributes.ClientId != NULL) *Attributes.ClientId = ClientId;
            if (Attributes.TebAddress != NULL) *Attributes.TebAddress = Teb;
        }

        if (!NT_SUCCESS(Status))
            PspTerminateThreadByPointer(Thread, Status, FALSE);
        else if ((CreateFlags & THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == 0)
            KeResumeThread(&Thread->Tcb);
        ObDereferenceObject(Thread);
    }

    if (!NT_SUCCESS(Status))
    {
        ZwClose(Handle);
        return Status;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *ThreadHandle = Handle;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        *ThreadHandle = Handle;
    }

    return Status;
}

static
NTSTATUS
NTAPI
PspLookupThreadToOpen(
    _In_ PCLIENT_ID ClientId,
    _Out_ PVOID *Object)
{
    PETHREAD Thread;
    NTSTATUS Status;

    if (ClientId->UniqueProcess != NULL)
        Status = PsLookupProcessThreadByCid(ClientId, NULL, &Thread);
    else
        Status = PsLookupThreadByThreadId(ClientId->UniqueThread, &Thread);

    if (NT_SUCCESS(Status)) *Object = Thread;
    return Status;
}

NTSTATUS
NTAPI
NtOpenThread(
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PCLIENT_ID ClientId)
{
    PAGED_CODE();

    return PspOpenObjectByIdOrName(ThreadHandle,
                                   DesiredAccess,
                                   ObjectAttributes,
                                   ClientId,
                                   PsThreadType,
                                   THREAD_ALL_ACCESS,
                                   PspLookupThreadToOpen);
}

/*
 * Walks the threads of a process, handing back the next one after the handle
 * the caller passes. A caller that passes none starts at the first thread.
 */
NTSTATUS
NTAPI
NtGetNextThread(
    _In_ HANDLE ProcessHandle,
    _In_opt_ HANDLE ThreadHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG HandleAttributes,
    _In_ ULONG Flags,
    _Out_ PHANDLE NewThreadHandle)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETHREAD Previous = NULL;
    PEPROCESS Process;
    PETHREAD Thread;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (Flags != 0) return STATUS_INVALID_PARAMETER;

    /* Every failure from here on leaves the caller's handle cleared */
    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(NewThreadHandle);
            *NewThreadHandle = NULL;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        *NewThreadHandle = NULL;
    }

    Status = ObReferenceObjectByHandle(ProcessHandle,
                                       PROCESS_QUERY_INFORMATION,
                                       PsProcessType,
                                       PreviousMode,
                                       (PVOID*)&Process,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    if (ThreadHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(ThreadHandle,
                                           0,
                                           PsThreadType,
                                           PreviousMode,
                                           (PVOID*)&Previous,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Process);
            return Status;
        }

        if (THREAD_TO_PROCESS(Previous) != Process)
        {
            ObDereferenceObject(Previous);
            ObDereferenceObject(Process);
            return STATUS_INVALID_PARAMETER;
        }
    }

    /* The walk consumes the reference it is given and gives one back, passing over threads the caller may not open */
    for (Thread = PsGetNextProcessThread(Process, Previous);
         Thread != NULL;
         Thread = PsGetNextProcessThread(Process, Thread))
    {
        Status = ObOpenObjectByPointer(Thread,
                                       HandleAttributes,
                                       NULL,
                                       DesiredAccess,
                                       PsThreadType,
                                       PreviousMode,
                                       &Handle);
        if (Status != STATUS_ACCESS_DENIED) break;
    }
    ObDereferenceObject(Process);

    if (Thread == NULL) return STATUS_NO_MORE_ENTRIES;
    ObDereferenceObject(Thread);

    if (!NT_SUCCESS(Status)) return Status;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *NewThreadHandle = Handle;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        *NewThreadHandle = Handle;
    }

    return Status;
}

#ifdef _WIN64

/*
 * Turns a request to make a 32-bit thread into the native one that actually
 * carries it. The 32-bit side keeps the stack and the state the caller gave,
 * written into a block of its own that the thread finds through its own
 * storage; the native side gets a stack and a state of its own, because that
 * is what the kernel returns through.
 */
NTSTATUS
NTAPI
PspPrepareWow64Thread(
    _In_ HANDLE ProcessHandle,
    _In_ PWOW64_CONTEXT Wow64Context,
    _Out_ PCONTEXT ThreadContext,
    _In_ PINITIAL_TEB Wow64InitialTeb,
    _Out_ PINITIAL_TEB InitialTeb)
{
    WOW64_CPU_INIT CpuInit;
    SIZE_T Size = sizeof(CpuInit);
    PVOID CpuArea = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Wow64InitialTeb);

    Status = PspAllocateUserStack(ProcessHandle,
                                  0,
                                  PSP_DEFAULT_STACK_RESERVE,
                                  PAGE_SIZE,
                                  0,
                                  InitialTeb);
    if (!NT_SUCCESS(Status)) return Status;

    /*
     * The 32-bit state is put where the thread can reach it, rather than
     * being carried in the native state, because it does not fit there.
     */
    Status = ZwAllocateVirtualMemory(ProcessHandle,
                                     &CpuArea,
                                     0,
                                     &Size,
                                     MEM_COMMIT | MEM_RESERVE,
                                     PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        SIZE_T Release = 0;

        ZwFreeVirtualMemory(ProcessHandle,
                            &InitialTeb->AllocatedStackBase,
                            &Release,
                            MEM_RELEASE);
        return Status;
    }

    RtlZeroMemory(&CpuInit, sizeof(CpuInit));
    CpuInit.Cpu.Machine = IMAGE_FILE_MACHINE_I386;
    CpuInit.Context = *Wow64Context;

    Status = ZwWriteVirtualMemory(ProcessHandle,
                                  CpuArea,
                                  &CpuInit,
                                  sizeof(CpuInit),
                                  NULL);
    if (!NT_SUCCESS(Status))
    {
        SIZE_T Release = 0;

        ZwFreeVirtualMemory(ProcessHandle, &CpuArea, &Release, MEM_RELEASE);
        ZwFreeVirtualMemory(ProcessHandle,
                            &InitialTeb->AllocatedStackBase,
                            &Release,
                            MEM_RELEASE);
        return Status;
    }

    RtlZeroMemory(ThreadContext, sizeof(*ThreadContext));
    PsArchInitializeUserThreadContext(ThreadContext,
                                      PspRtlUserThreadStart,
                                      NULL,
                                      NULL,
                                      InitialTeb->StackBase);

    KiInitializeWow64ThreadContext(ThreadContext,
                                   Wow64Context->Eip,
                                   Wow64Context->Eax,
                                   (ULONG_PTR)CpuArea);

    return STATUS_SUCCESS;
}

#endif

/*
 * Marks an APC as belonging to a thread that runs 32-bit code, so the
 * dispatcher that delivers it uses the 32-bit shape of the call.
 */
NTSTATUS
NTAPI
PsWrapApcWow64Thread(
    _Inout_ PVOID *ApcContext,
    _Inout_ PVOID *ApcRoutine)
{
    UNREFERENCED_PARAMETER(ApcContext);
    UNREFERENCED_PARAMETER(ApcRoutine);

    /* TODO: wrap the routine in the 32-bit APC thunk once one exists */
    return STATUS_SUCCESS;
}
